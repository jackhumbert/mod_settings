#include <algorithm>
#include <atomic>
#include "INIReader.h"
#include "ModConfigVar.hpp"
#include "Red/TypeInfo/Macros/Definition.hpp"
#include "RuntimeVariable.hpp"
#include "ScriptData.hpp"
#include "ScriptDefinitions/ScriptDefinitions.hpp"
#include "Scripting/RTTIRegistrar.hpp"
#include "Utils.hpp"
#include "stdafx.hpp"
#include <ModSettings/ModSettings.hpp>
#include "ModSettings.hpp"
#include "Variable.hpp"
#include <RED4ext/Scripting/Natives/Generated/user/SettingsVar.hpp>
#include <RED4ext/Scripting/Natives/Generated/user/SettingsVarBool.hpp>
#include <RED4ext/Scripting/Natives/Generated/user/SettingsVarFloat.hpp>
#include <RED4ext/Scripting/Natives/Generated/user/SettingsVarInt.hpp>
#include <RED4ext/Scripting/Natives/Generated/user/SettingsVarListInt.hpp>
#include <RedLib.hpp>
#include <iostream>
#include <cerrno>
#include <cstring>
#include <set>
#include <string>
#include <Hooks/ApplyOverrides.hpp>

namespace ModSettings {

INIReader reader;
// set when user.ini exists but could not be opened or parsed; WriteToFile then
// refuses to overwrite it so the user's settings are not replaced with defaults
bool readFailed = false;

static std::string ToLower(std::string str) {
  std::transform(str.begin(), str.end(), str.begin(), ::tolower);
  return str;
}

const std::filesystem::path configPath = Utils::GetRootDir() / "red4ext" / "plugins" / "mod_settings" / "user.ini";

ModSettings modSettings = ModSettings();

Manager * gameinputManager = nullptr;

ModSettings::ModSettings() {}

Handle<ModSettings> ModSettings::GetInstance() { return Handle<ModSettings>(&modSettings); }

// the variables with a pending change (CountChange). The registry is rebuilt when scripts reload and its old
// variables are left behind, not deleted: a new generation stops them counting.
static std::atomic<int32_t> pendingChanges = 0;
static std::atomic<uint32_t> countGeneration = 1;

void ModSettings::CountChange(bool changed, uint32_t &countedIn) {
  auto generation = countGeneration.load();
  auto counted = countedIn == generation;
  if (changed && !counted) {
    countedIn = generation;
    pendingChanges++;
  } else if (!changed && counted) {
    countedIn = 0;
    pendingChanges--;
  }
  modSettings.changesRequested = pendingChanges > 0;
}

void ModSettings::ClearVariables() {
  modSettings.mods.clear();
  countGeneration++;
  pendingChanges = 0;
  modSettings.changesRequested = false;
}

std::shared_mutex queuedVariables_lock;
std::vector<Variable*> queuedVariables;

void AddVariable(Variable* variable) {
  std::unique_lock _(queuedVariables_lock);
  queuedVariables.emplace_back(variable);
}

uint32_t ApiVersion() { return 2; }

void __fastcall ModSettings::ProcessScriptData(const CScriptedDataEnvironment *scriptData) {
  auto self = ModSettings::GetInstance();
  if (scriptData) {
    // The game releases several script environments per launch (3 on 2.5, more
    // with mod.io script mods) and only one holds the compiled mods. Keep the
    // registry from that one instead of letting a later, empty one wipe it.
    auto settingsProps = 0u;
    for (const auto &scriptClass : scriptData->classes)
      for (const auto &prop : scriptClass->properties)
        if (prop->attributes.size && prop->IsValid())
          settingsProps++;
    sdk->logger->InfoF(pluginHandle, "Script data: %u classes, %u Mod Settings properties",
                       scriptData->classes.size, settingsProps);
    if (!settingsProps && !self->mods.empty())
      return;
    ModSettings::ReadFromFile();
    ModSettings::ClearVariables();
    for (const auto &scriptClass : scriptData->classes) {
      for (const auto &prop : scriptClass->properties) {
        // filter out inherited props?
        // if (scriptClass->parent) {
        //   auto found = false;
        //   for (const auto &parentProp : scriptClass->parent->properties) {
        //     found |= prop->name == parentProp->name;
        //   }
        //   if (found)
        //     continue;
        // }
        if (prop->attributes.size) {
          if (prop->IsValid()) {
            auto modName = prop->ReadProperty("ModSettings.mod");
            if (!self->mods.contains(modName)) {
              self->mods[modName] = new Mod(modName);
            }
            auto mod = self->mods[modName];

            std::unique_lock _(*mod->classes_lock);
            if (!mod->classes.contains(scriptClass->name)) {
              // mod->classes[scriptClass->name] = ModClass(scriptClass->name, ToClass(scriptClass->name), &mod);
              mod->classes[scriptClass->name] = new ModClass {
                .name = scriptClass->name,
                .type = ToClass(scriptClass->name),
                .mod = mod
              };
            }
            auto modClass = mod->classes[scriptClass->name];

            auto categoryName = prop->ReadProperty("ModSettings.category");
            if (!modClass->categories.contains(categoryName)) {
              modClass->categories[categoryName] = new ModCategory {
                .name = categoryName,
                .modClass = modClass
              };
            }
            auto category = modClass->categories[categoryName];
            // the category's order from the first of its fields in this class that gives one
            if (category->order == ModCategory::kUnordered)
              prop->ReadProperty<uint32_t>("ModSettings.category.order", &category->order, ModCategory::kUnordered);

            auto variable = new ModVariable {
              .name = prop->name,
              .type = CRTTISystem::Get()->GetType(prop->type->name),
              .configVarType = CRTTISystem::Get()->GetClass(ToConfigVar(prop->type->name)),
              .dependency = prop->ReadDependency(scriptClass->name),
              .category = category,
              .implicitOrder = (uint32_t)category->variables.size()
            };
            
            if (variable->SetRuntimeVariable(prop)) {
              category->variables[prop->name] = variable;
              modClass->SetDefaultValue(variable->name, variable->runtimeVar->GetAcceptedValue());
              sdk->logger->InfoF(pluginHandle, "Loaded %s.%s", modClass->name.ToString(), variable->name.ToString());
            } else {
              sdk->logger->WarnF(pluginHandle, "%s.%s: type '%s' is not supported and was ignored", modClass->name.ToString(), prop->name.ToString(), prop->type->name.ToString());
            }
          }
        }
      }
    }
    std::shared_lock _(queuedVariables_lock);
    for (const auto &var : queuedVariables) {
      CNamePool::Add(var->modName);
      if (!self->mods.contains(var->modName)) {
        self->mods[var->modName] = new Mod(var->modName);
      }
      auto mod = self->mods[var->modName];

      auto modClassName = CNamePool::Add(var->className);
      ModClass *modClass;
      {
        // exclusive from the start: upgrading a shared_lock to a unique_lock
        // on the same thread deadlocks (SRW locks are not recursive), and
        // release it before the callback below runs
        std::unique_lock _(*mod->classes_lock);
        if (!mod->classes.contains(modClassName)) {
          mod->classes[modClassName] = new ModClass {
            .name = modClassName,
            .mod = mod
          };
        }
        modClass = mod->classes[modClassName];
      }

      auto categoryName = CNamePool::Add(var->categoryName);
      if (!modClass->categories.contains(categoryName)) {
        modClass->categories[categoryName] = new ModCategory {
          .name = categoryName,
          .modClass = modClass
        };
      }
      auto category = modClass->categories[categoryName];

      auto variableName = CNamePool::Add(var->propertyName);
      auto variable = new ModVariable {
        .name = variableName,
        .type = CRTTISystem::Get()->GetType(var->type),
        .configVarType = CRTTISystem::Get()->GetClass(ToConfigVar(var->type)),
        .dependency = var->dependency,
        .category = category,
        .implicitOrder = (uint32_t)category->variables.size()
      };

      if (variable->CreateRuntimeVariable(*var)) {
        category->variables[variableName] = variable;
        modClass->RegisterCallback(var->callback);
        (*var->callback)(var->categoryName, var->propertyName, CallbackValue(variable->type, variable->runtimeVar));
        sdk->logger->InfoF(pluginHandle, "Loaded '%s'.%s", var->modName, var->propertyName);
      } else {
        sdk->logger->ErrorF(pluginHandle, "Could not create runtime variable for %s (a type this Mod Settings does not know)", var->propertyName);
      }
    }
    // resolve dependencies
    for (auto &[_, mod] : self->mods) {
      std::shared_lock classesLock(*mod->classes_lock);
      for (auto &[_, modClass] : mod->classes) {
        for (auto &[_, category] : modClass->categories) {
          for (auto &[_, variable] : category->variables) {
            if (variable->dependency.propertyName) {
              if (mod->classes.contains(variable->dependency.className)) {
                auto &depClass = mod->classes[variable->dependency.className];
                for (auto &[_, depCategory] : depClass->categories) {
                  if (depCategory->variables.contains(variable->dependency.propertyName)) {
                      variable->dependency.variable = depCategory->variables[variable->dependency.propertyName];
                  } 
                }
              }
            }
          }
        }
      }
    }
    // the registry was rebuilt: attach listeners registered before it existed
    std::vector<WeakHandle<IScriptable>> classListeners;
    {
      std::unique_lock _(self->classListeners_lock);
      classListeners = self->classListeners;
    }
    for (auto &weak : classListeners) {
      if (auto listener = weak.Lock()) {
        auto matched = AttachClassListener(listener);
        sdk->logger->InfoF(pluginHandle, "Listener %s attached to %u classes", listener->GetType()->GetName().ToString(), matched);
      }
    }
  }
}

// void ModSettings::AddVariable(ModSettingsVariable *variable) {
//   auto self = ModSettings::GetInstance();

//   std::shared_lock _(self->variables_lock);
//   variable->SetRequestedValues();
//   self->variables.EmplaceBack(variable);

//   auto modVars = self->variablesByMod.Get(variable->Mod());
//   if (modVars) {
//     modVars->EmplaceBack(variable);
//   } else {
//     auto ra = DynArray<ModSettingsVariable *>(new Memory::DefaultAllocator);
//     ra.EmplaceBack(variable);
//     self->variablesByMod.Insert(variable->Mod(), ra);
//     self->mods.EmplaceBack(variable->Mod());
//   }

//   auto classVars = self->variablesByClass.Get(variable->ClassName());
//   if (classVars) {
//     classVars->EmplaceBack(variable);
//   } else {
//     auto ra = DynArray<ModSettingsVariable *>(new Memory::DefaultAllocator);
//     ra.EmplaceBack(variable);
//     self->variablesByClass.Insert(variable->ClassName(), ra);
//     self->classes.EmplaceBack(variable->ClassName());
//   }

//   if (variable->Category() != "None") {
//     auto modCategories = self->categoriesByMod.Get(variable->Mod());
//     if (modCategories) {
//       auto found = false;
//       for (const auto &category : *modCategories) {
//         found |= (variable->Category() == category);
//       }
//       if (!found) {
//         modCategories->EmplaceBack(variable->Category());
//       }
//     } else {
//       auto ra = DynArray<CName>(new Memory::DefaultAllocator);
//       ra.EmplaceBack(variable->Category());
//       self->categoriesByMod.Insert(variable->Mod(), ra);
//     }
//   }
// }

DynArray<CName> ModSettings::GetMods() {
  auto array = DynArray<CName>(new Memory::DefaultAllocator);

  std::vector<CName> names;
  for (auto itr = modSettings.mods.begin(); itr != modSettings.mods.end(); ++itr) {
    names.push_back(itr->first);
  }

  sort(names.begin(), names.end(), [=](CName& a, CName& b)
  {
    return std::string(a.ToString()) < std::string(b.ToString());
  });

  for (auto const &modName : names) {
    array.EmplaceBack(modName);
  }
  return array;
}

DynArray<CName> ModSettings::GetCategories(CName modName) {
  auto array = DynArray<CName>(new Memory::DefaultAllocator);
  std::vector<std::pair<CName, ModCategory*>> modCategories;
  // mods[] would insert a null Mod for an unknown name and crash on it
  if (!modSettings.mods.contains(modName))
    return array;
  for (auto const &[modClassName, modClass] : modSettings.mods[modName]->classes) {
    for (auto itr = modClass->categories.begin(); itr != modClass->categories.end(); ++itr ) {
      modCategories.push_back(*itr); 
    }
  }
  // a category can be in several classes (a mod's script fields and the variables it adds from C++, which give none):
  // its order is the lowest any of them gives, and those with none keep the order they were found in, last
  std::map<CName, uint32_t> orderOf;
  for (auto const &[categoryName, category] : modCategories) {
    auto [it, added] = orderOf.emplace(categoryName, category->order);
    if (!added)
      it->second = std::min(it->second, category->order);
  }
  std::stable_sort(modCategories.begin(), modCategories.end(),
                   [&](const std::pair<CName, ModCategory *> &a, const std::pair<CName, ModCategory *> &b) {
                     return orderOf[a.first] < orderOf[b.first];
                   });
  for (auto const &[categoryName, category] : modCategories) {
    if (categoryName != "None" && !category->variables.empty()) {
      auto position = std::find(array.begin(), array.end(), categoryName);
      if (position == array.end())
        array.EmplaceBack(categoryName);
    }
  }
  return array;
}

DynArray<Handle<IScriptable>> ModSettings::GetVars(CName modName, CName categoryName) {
  auto array = DynArray<Handle<IScriptable>>(new Memory::DefaultAllocator);
  if (modSettings.mods.contains(modName)) {
    std::vector<ModVariable*> variables;
    for (auto &[modClassName, modClass] : modSettings.mods[modName]->classes) {
      if (modClass->categories.contains(categoryName)) {
        for (auto const &[variableName, variable] : modClass->categories[categoryName]->variables) {
          if (variable->IsEnabled()) {
            variables.emplace_back(variable);
          }
        }
      }
    }
    std::sort(variables.begin(), variables.end(), [=](ModVariable*& a, ModVariable*& b) {
      return a->GetOrder() < b->GetOrder();
    });
    for (auto const variable : variables) {
      auto configVar = variable->ToConfigVar();
      if (configVar) {
        array.EmplaceBack(Handle(configVar));
      }
    }
  }
  return array;
}

uint32_t applyOverridesCallNumber = 0;

void ModSettings::AddOverrides(Manager* manager) {
  gameinputManager = manager;
  uint32_t replaced = 0, unchanged = 0, notFound = 0;
  for (const auto &[modName, mod] : modSettings.mods) {
    std::unique_lock _(*mod->classes_lock);
    for (const auto &[className, modClass] : mod->classes) {
      for (const auto &[categoryName, category] : modClass->categories) {
        for (const auto &[variableName, variable] : category->variables) {
          if (variable->type->GetName() == "EInputKey") {
            auto name = variable->name.ToString();
            auto key = *(EInputKey*)variable->runtimeVar->GetAcceptedValue();
            auto status = manager->Override(name, (uint16_t)key, applyOverridesCallNumber);
            if (status == Manager::OverrideStatus::NotFound) {
              notFound++;
              // A mod may read an EInputKey setting itself (an Input/Key callback) and have no overridableUI
              // mapping on purpose, so a miss is not an error. Said once per setting, then only at debug,
              // since the game runs this pass many times a session (issue #36).
              static std::set<std::string> reportedMisses;
              auto missKey = std::string(modName.ToString()) + "." + className.ToString() + "." + name;
              if (reportedMisses.insert(missKey).second) {
                sdk->logger->InfoF(pluginHandle,
                                   "overridableUI \"%s\" not found (%s, %s): no Input Loader mapping uses it, so the "
                                   "key is only what the mod reads itself",
                                   name, modName.ToString(), className.ToString());
              } else {
                sdk->logger->DebugF(pluginHandle, "overridableUI \"%s\" not found (%s, %s)", name, modName.ToString(),
                                    className.ToString());
              }
            } else if (status & Manager::OverrideStatus::Replaced) {
              replaced++;
              sdk->logger->InfoF(pluginHandle, "overridableUI \"%s\" set to key %u", name, (uint32_t)key);
            } else {
              unchanged++;
            }
          }
        }
      }
    }
  }
  sdk->logger->InfoF(pluginHandle, "Key binding overrides, call %u on thread %u: %u mods, %u replaced, %u unchanged, %u not found",
                     applyOverridesCallNumber, GetCurrentThreadId(), (uint32_t)modSettings.mods.size(), replaced, unchanged, notFound);
  applyOverridesCallNumber++;
}

void ModSettings::BackupFile() {
  std::error_code ec;
  if (!std::filesystem::exists(configPath, ec)) {
    return;
  }
  auto backupPath = configPath;
  backupPath += ".bak";
  if (std::filesystem::copy_file(configPath, backupPath, std::filesystem::copy_options::overwrite_existing, ec)) {
    sdk->logger->InfoF(pluginHandle, "User settings backed up to: %s", backupPath.string().c_str());
  } else {
    sdk->logger->WarnF(pluginHandle, "Could not back up user settings to %s: %s", backupPath.string().c_str(), ec.message().c_str());
  }
}

// Writes an entry read from user.ini back out unchanged
static void WriteEntry(std::ofstream &stream, const INIReader::Entry &entry) {
  stream << entry.name << " = ";
  for (const auto c : entry.value) {
    stream << c;
    if (c == '\n') {
      stream << "  "; // keep continuation lines parseable
    }
  }
  stream << "\n";
}

void ModSettings::WriteToFile() {
  auto outputPath = configPath;
  if (readFailed) {
    outputPath += ".new";
    sdk->logger->WarnF(pluginHandle, "User settings could not be read at startup; writing to %s instead of overwriting %s", outputPath.string().c_str(), configPath.string().c_str());
  } else {
    ModSettings::BackupFile();
  }
  std::ofstream configFile(outputPath);
  if (!configFile.is_open()) {
    sdk->logger->WarnF(pluginHandle, "Could not write to file: %s", outputPath.string().c_str());
    return;
  }

  // registered classes by lower-case name (INIReader lookups are case-insensitive)
  std::map<std::string, std::pair<Mod *, ModClass *>> registered;
  for (const auto &[modName, mod] : modSettings.mods) {
    std::shared_lock _(*mod->classes_lock);
    for (const auto &[className, modClass] : mod->classes) {
      registered[ToLower(className.ToString())] = {mod, modClass};
    }
  }

  const auto &entries = reader.Entries();
  uint32_t preservedSections = 0;
  uint32_t preservedKeys = 0;

  auto writeClass = [&](Mod *mod, ModClass *modClass, const std::string &lowerClassName) {
    std::unique_lock _(*mod->classes_lock);
    configFile << "[" << modClass->name.ToString() << "]\n";
    std::set<std::string> writtenKeys;
    for (const auto &[categoryName, category] : modClass->categories) {
      for (const auto &[variableName, variable] : category->variables) {
        configFile << *variable;
        writtenKeys.insert(ToLower(variable->runtimeVar->name.ToString()));
      }
    }
    // keys of this class that were in the file but are not registered this session
    for (const auto &entry : entries) {
      if (ToLower(entry.section) == lowerClassName && !writtenKeys.contains(ToLower(entry.name))) {
        WriteEntry(configFile, entry);
        preservedKeys++;
      }
    }
    modClass->NotifyListeners();
    configFile << "\n";
  };

  // sections in the order they were read, so the file stays stable between sessions
  std::set<std::string> written;
  for (const auto &entry : entries) {
    auto lowerSection = ToLower(entry.section);
    if (written.contains(lowerSection)) {
      continue;
    }
    written.insert(lowerSection);
    auto found = registered.find(lowerSection);
    if (found != registered.end()) {
      writeClass(found->second.first, found->second.second, lowerSection);
    } else {
      // no mod registered this section (mod removed or disabled): carry it over untouched
      configFile << "[" << entry.section << "]\n";
      for (const auto &other : entries) {
        if (ToLower(other.section) == lowerSection) {
          WriteEntry(configFile, other);
          preservedKeys++;
        }
      }
      configFile << "\n";
      preservedSections++;
    }
  }
  // classes registered this session that were not in the file yet
  for (const auto &[lowerClassName, modAndClass] : registered) {
    if (!written.contains(lowerClassName)) {
      writeClass(modAndClass.first, modAndClass.second, lowerClassName);
    }
  }

  configFile.close();
  sdk->logger->InfoF(pluginHandle, "User settings written to file: %s (%u registered classes, %u unregistered sections and %u unregistered keys preserved)", outputPath.string().c_str(), (uint32_t)registered.size(), preservedSections, preservedKeys);
}

bool ModSettings::GetSettingString(CName className, CName propertyName, CString *value) {
  std::string defaultValue = "";
  auto valueStr = reader.Get(className.ToString(), propertyName.ToString(), defaultValue);
  if (valueStr != defaultValue) {
    *value = CString(valueStr.c_str());
    return true;
  } else {
    return false;
  }
}

void ModSettings::ReadValueFromFile(CScriptedDataProperty *prop, ScriptInstance pointer) {
  CString settingFromFile;
  if (ModSettings::GetSettingString(prop->parent->name, prop->name, &settingFromFile)) {
    prop->FromString(pointer, settingFromFile);
  }
}

void ModSettings::ReadFromFile() {
  readFailed = false;
  reader = INIReader();

  std::error_code ec;
  if (!std::filesystem::exists(configPath, ec)) {
    sdk->logger->InfoF(pluginHandle, "No user settings file at %s, using defaults", configPath.string().c_str());
    return;
  }

  // open with the wide path: fopen() with a narrow path fails when the game
  // folder contains characters outside the system code page
  auto file = _wfopen(configPath.c_str(), L"r");
  if (!file) {
    readFailed = true;
    sdk->logger->WarnF(pluginHandle, "Could not open user settings file %s (%s); using defaults, it will not be overwritten", configPath.string().c_str(), std::strerror(errno));
    return;
  }
  reader = INIReader(file);
  fclose(file);

  auto error = reader.ParseError();
  if (error != 0) {
    readFailed = true;
    sdk->logger->WarnF(pluginHandle, "Parse error on line %d of %s; settings on other lines were loaded, the file will not be overwritten until it is fixed", error, configPath.string().c_str());
  } else if (reader.Entries().empty()) {
    sdk->logger->WarnF(pluginHandle, "User settings file %s is empty, using defaults", configPath.string().c_str());
  }
  sdk->logger->InfoF(pluginHandle, "Read user settings from %s: %u sections, %u keys", configPath.string().c_str(), (uint32_t)reader.Sections().size(), (uint32_t)reader.Entries().size());
}

// whether any variable of any mod has a requested value it has not accepted
bool ModSettings::HasChanges() {
  for (const auto &[modName, mod] : modSettings.mods) {
    std::shared_lock _(*mod->classes_lock);
    for (const auto &[modClassName, modClass] : mod->classes) {
      for (const auto &[categoryName, category] : modClass->categories) {
        for (const auto &[variableName, variable] : category->variables) {
          if (variable->runtimeVar->HasChange())
            return true;
        }
      }
    }
  }
  return false;
}

void ModSettings::AcceptChanges() {
  // Back accepts on every close, changes or not. With nothing changed there is nothing to save (rewriting would also
  // replace user.ini.bak with a copy of user.ini), no key binding to apply, and no listener to call: mods react to
  // OnModSettingsChange (one re-applied its cyberware capacity and unequipped cyberware on merely opening the page).
  if (!HasChanges())
    return;
  ModSettings::WriteToFile();
  if (gameinputManager != nullptr)
    Manager_ApplyOverrides(gameinputManager);
  else
    sdk->logger->Warn(pluginHandle, "Key binding changes not applied: the game's input manager was not captured");
  modSettings.NotifyListeners();
}

void ModSettings::RestoreDefaults(CName modName) {
  if (modSettings.mods.contains(modName)) {
    auto mod = modSettings.mods[modName];
    for (auto [modClassName, modClass] : mod->classes) {
      for (auto [categoryName, category] : modClass->categories) {
        for (auto [variableName, variable] : category->variables) {
          variable->RestoreDefault();
        }
      }
    }
    modSettings.NotifyListeners();
  }
}

void ModSettings::RejectChanges() {
  for (auto [modName, mod] : modSettings.mods) {
    for (auto [modClassName, modClass] : mod->classes) {
      for (auto [categoryName, category] : modClass->categories) {
        for (auto [variableName, variable] : category->variables) {
          variable->RejectChange();
        }
      }
    }
  }
  modSettings.NotifyListeners();
}

void ModSettings::NotifyListeners() {
  // std::shared_lock _(listeners_lock);
  this->listeners_lock.LockShared();
  auto listeners = this->listeners;
  this->listeners_lock.UnlockShared();
  // call back outside the lock: a listener that (un)registers itself from
  // the callback would otherwise take the exclusive lock on the thread that
  // holds the shared one and spin forever
  for (auto &[id, listener] : listeners) {
    if (listener) {
      auto instance = listener.Lock();
      auto func = instance->GetType()->GetFunction("OnModSettingsChange");
      if (func) {
        // if (func->fullName == "OnModSettingsChange;Bool") {
        //   // RED4ext::StackArgs_t args;
        //   // args.emplace_back(RED4ext::CRTTISystem::Get()->GetType("Bool"), &changesRequested);
        //   RED4ext::ExecuteFunction(instance, func, nullptr, changesRequested);
        // } else {
          RED4ext::ExecuteFunction(instance, func, nullptr);
        // }
      }
    } else {
      // remove?
    }
  }
}

void ModSettings::NotifyListenersRequested(CName aGroupPath, CName aVarName) {
  // std::shared_lock _(listeners_lock);
  this->listeners_lock.LockShared();
  auto listeners = this->listeners;
  this->listeners_lock.UnlockShared();
  // call back outside the lock: a listener that (un)registers itself from
  // the callback would otherwise take the exclusive lock on the thread that
  // holds the shared one and spin forever
  for (auto &[id, listener] : listeners) {
    if (listener) {
      auto instance = listener.Lock();
      auto func = instance->GetType()->GetFunction("OnModVariableChangeRequested");
    
      if (func) {
        // RED4ext::StackArgs_t args;
        // RED4ext::CName groupPath = aGroupPath;
        // RED4ext::CName varName = aVarName;
        // args.emplace_back(RED4ext::CRTTISystem::Get()->GetType("CName"), &groupPath);
        // args.emplace_back(RED4ext::CRTTISystem::Get()->GetType("CName"), &varName);
        RED4ext::ExecuteFunction(instance, func, nullptr, aGroupPath, aVarName);
      }
    } else {
      // remove?
    }
  }
}

void ModSettings::NotifyListenersAccepted(CName aGroupPath, CName aVarName) {
  // std::shared_lock _(listeners_lock);
  this->listeners_lock.LockShared();
  auto listeners = this->listeners;
  this->listeners_lock.UnlockShared();
  // call back outside the lock: a listener that (un)registers itself from
  // the callback would otherwise take the exclusive lock on the thread that
  // holds the shared one and spin forever
  for (auto &[id, listener] : listeners) {
    if (listener) {
      auto instance = listener.Lock();
      auto func = instance->GetType()->GetFunction("OnModVariableChangeAccepted");
    
      if (func) {
        // RED4ext::StackArgs_t args;
        // RED4ext::CName groupPath = aGroupPath;
        // RED4ext::CName varName = aVarName;
        // args.emplace_back(RED4ext::CRTTISystem::Get()->GetType("CName"), &groupPath);
        // args.emplace_back(RED4ext::CRTTISystem::Get()->GetType("CName"), &varName);
        RED4ext::ExecuteFunction(instance, func, nullptr, aGroupPath, aVarName);
      }
    } else {
      // remove?
    }
  }
}

void ModSettings::RegisterListenerToModifications(const Handle<IScriptable> &listener) {
  if (listener) {
    // std::unique_lock _(modSettings.listeners_lock);
    modSettings.listeners_lock.Lock();
    modSettings.listeners[listener->unk28] = listener;
    modSettings.listeners_lock.Unlock();
  }
}

void ModSettings::UnregisterListenerToModifications(const Handle<IScriptable> &listener) {
  if (listener) {
    // std::unique_lock _(modSettings.listeners_lock);
    modSettings.listeners_lock.Lock();
    modSettings.listeners.erase(listener->unk28);
    modSettings.listeners_lock.Unlock();
  }
}

// Registers the listener with each registered class in its hierarchy, which
// also gives it the current values; returns how many classes matched
uint32_t ModSettings::AttachClassListener(const Handle<IScriptable> &listener) {
  uint32_t matched = 0;
  auto type = listener->GetType();
  do {
    auto className = type->GetName();
    for (auto &[modName, mod] : modSettings.mods) {
      if (mod->classes.contains(className)) {
        mod->classes[className]->RegisterListener(listener);
        matched++;
      }
    }
    type = type->parent;
  } while (type);
  return matched;
}

void ModSettings::RegisterListenerToClass(const Handle<IScriptable> &listener) {
  if (listener) {
    {
      std::unique_lock _(modSettings.classListeners_lock);
      std::erase_if(modSettings.classListeners, [&](const WeakHandle<IScriptable> &other) {
        return other.Expired() || other.instance == listener.instance;
      });
      modSettings.classListeners.emplace_back(listener);
    }
    if (!AttachClassListener(listener))
      sdk->logger->InfoF(pluginHandle, "Listener %s registered before its class; attached once the script data is processed",
                         listener->GetType()->GetName().ToString());
  }
}

void ModSettings::UnregisterListenerToClass(const Handle<IScriptable> &listener) {
  if (listener) {
    {
      std::unique_lock _(modSettings.classListeners_lock);
      std::erase_if(modSettings.classListeners, [&](const WeakHandle<IScriptable> &other) {
        return other.Expired() || other.instance == listener.instance;
      });
    }
    auto type = listener->GetType();
    do {
      auto className = type->GetName();
      for (auto &[modName, mod] : modSettings.mods) {
        if (mod->classes.contains(className)) {
          mod->classes[className]->UnregisterListener(listener);
        }
      }
      type = type->parent;
    } while (type);
  }
}

// friend struct Red ::TypeInfoBuilder<Red ::Scope ::For<ModSettings>()>;
// friend class Red ::ClassDescriptor<ModSettings>;

CClass *ModSettings::GetNativeType() { return Red::GetClass<ModSettings>(); }

Memory::IAllocator *ModSettings::GetAllocator() { return Memory::RTTIAllocator::Get(); }

} // namespace ModSettings

RTTI_DEFINE_CLASS(ModSettings::ModSettings, "ModSettings", {
  RTTI_METHOD(GetInstance);
  RTTI_METHOD(GetMods);
  RTTI_METHOD(GetVars);
  RTTI_METHOD(GetCategories);
  RTTI_METHOD(AcceptChanges);
  RTTI_METHOD(RejectChanges);
  RTTI_METHOD(RestoreDefaults);
  RTTI_METHOD(RegisterListenerToClass);
  RTTI_METHOD(UnregisterListenerToClass);
  RTTI_METHOD(RegisterListenerToModifications);
  RTTI_METHOD(UnregisterListenerToModifications);
  RTTI_PROPERTY(changesRequested);
});