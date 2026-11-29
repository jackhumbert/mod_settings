#pragma once
#include "IRuntimeVariable.hpp"
#include "ScriptDefinitions/ScriptProperty.hpp"
#include "ModSettings.hpp"
#include <RED4ext/Common.hpp>
#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/userRuntimeSettingsVar.hpp>
#include "EnumText.hpp"
#include "StringText.hpp"
#include <algorithm>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

namespace ModSettings {

template <typename T> struct RuntimeVariable : public IRuntimeVariable {
  RuntimeVariable(CScriptedDataProperty *prop) : IRuntimeVariable(prop) {
    T _value, _defaultValue;
    prop->ReadDefaultValue(&_defaultValue);
    SetDefaultValue(&_defaultValue);
    _value = _defaultValue;
    ModSettings::ReadValueFromFile(prop, &_value);
    LoadValue(&_value);
  }

  RuntimeVariable(RED4ext::CName modName, RED4ext::CName className, RED4ext::CName propertyName, RED4ext::CName displayName,
                  RED4ext::CName description, uint32_t order, T _defaultValue)
      : IRuntimeVariable(modName, className, propertyName, displayName, description, order) {
    SetDefaultValue(&_defaultValue);
    T _value = _defaultValue;
    ModSettings::ReadValueFromFile(className, propertyName, &_value);
    LoadValue(&_value);
  }

  // overrides

  virtual inline bool __fastcall WasModifiedSinceLastSave() override {
    return importPolicy != RED4ext::user::EConfigVarImportPolicy::Ignore && savedValue != acceptedValue;
  }

  virtual inline bool __fastcall HasChange() override { return requestedValue != acceptedValue; }

  virtual inline bool __fastcall IsDefault() override {
    T value;
    if (HasChange()) {
      value = requestedValue;
    } else {
      value = acceptedValue;
    }
    return value == defaultValue;
  }

  virtual inline bool __fastcall RestoreDefault(uint8_t a1) override {
    auto wasDefault = IsDefault();
    if (wasDefault)
      return !wasDefault;
    unk44 = a1;
    if (((a1 - 2) & 0xFD) != 0) {
      if (((a1 - 1) & 0xFD) != 0) {
        if (!a1) {
          SetRequestedValue(&defaultValue);
          // UserSettings = GetUserSettings();
          // AddSettingsDataToSettings(UserSettings, a1);
        }
        return !wasDefault;
      }
    UpdateImmediately:
      SetRequestedValue(&defaultValue);
      // v9 = GetUserSettings();
      // sub_7FF62769C390(v9, a1);
      return !wasDefault;
    }
    switch (updatePolicy) {
    case RED4ext::user::EConfigVarUpdatePolicy::Disabled:
      return !wasDefault;
    case RED4ext::user::EConfigVarUpdatePolicy::Immediately:
      goto UpdateImmediately;
    case RED4ext::user::EConfigVarUpdatePolicy::ConfirmationRequired:
      SetRequestedValue(&defaultValue);
      // v8 = GetUserSettings();
      // SettingsConfirmChange_0(v8, a1);
      break;
    case RED4ext::user::EConfigVarUpdatePolicy::RestartRequired:
      SetRequestedValue(&defaultValue);
      // v7 = GetUserSettings();
      // SettingsRestartRequired_0(v7, a1);
      break;
    case RED4ext::user::EConfigVarUpdatePolicy::LoadLastCheckpointRequired:
      SetRequestedValue(&defaultValue);
      // v6 = GetUserSettings();
      // SettingsLoadLastCheckpoint_0(v6, a1);
      break;
    default:
      // LogError_f("E:\\R6.Release\\dev\\src\\common\\redConfig\\include\\inGameConfigVar.hpp", 44, line,
      //            "Unknown in-game config var update policy (%d)", (unsigned __int8)a1->updatePolicy);
      //__debugbreak();
      break;
    }
    return !wasDefault;
  }

  virtual inline void __fastcall SetRequestedValue(void *value) override {
    requestedValue = *(T *)value;
    CountChange();

    auto ms = ModSettings::GetInstance();
    ms->NotifyListenersRequested(this->groupPath, this->name);
  }

  virtual inline void __fastcall AcceptChange() override { 
    acceptedValue = requestedValue;
    CountChange();

    auto ms = ModSettings::GetInstance();
    ms->NotifyListenersAccepted(this->groupPath, this->name);
  }

  virtual inline void __fastcall RejectChange() override { 
    requestedValue = acceptedValue;
    CountChange();
  }

  virtual inline void __fastcall MarkAsSaved() override { 
    savedValue = acceptedValue;
  }

  virtual inline void __fastcall LoadValue(void *value) override {
    savedValue = *(T *)value;
    requestedValue = *(T *)value;
    acceptedValue = *(T *)value;
    CountChange();
  }

  // every change to the requested or accepted value ends here, so Mod Settings' count of pending changes (and
  // changesRequested) follows this variable both ways: a value moved and back is no longer pending
  inline void CountChange() { ModSettings::CountChange(requestedValue != acceptedValue, this->countedIn); }

  // custom virtuals

  virtual void __fastcall GetValueToWrite(char *value) override;

  virtual inline RED4ext::ScriptInstance *__fastcall GetRequestedValue() override {
    return (RED4ext::ScriptInstance *)&requestedValue;
  }

  virtual inline RED4ext::ScriptInstance *__fastcall GetAcceptedValue() override {
    return (RED4ext::ScriptInstance *)&acceptedValue;
  }

  virtual inline void __fastcall SetDefaultValue(void *value) override { 
    defaultValue = *(T *)value;
  }

  T acceptedValue;
  T defaultValue;
  T requestedValue;
  T savedValue;
};

template <typename T> struct RuntimeVariableRange : RuntimeVariable<T> {
  inline RuntimeVariableRange(CScriptedDataProperty *prop) : RuntimeVariable<T>(prop) {
    this->type = RED4ext::user::EConfigVarType::Int;
    prop->ReadProperty("ModSettings.step", &this->stepValue, (T)1);
    prop->ReadProperty("ModSettings.min", &this->minValue, (T)0);
    prop->ReadProperty("ModSettings.max", &this->maxValue, (T)10);
    KeepInInt32();
  }
  
  inline RuntimeVariableRange(CName modName, CName className, CName propertyName, CName displayName, CName description, uint32_t order,
                             T defaultValue, T stepValue, T minValue, T maxValue)
      : RuntimeVariable<T>(modName, className, propertyName, displayName, description, order, defaultValue) {
    this->type = RED4ext::user::EConfigVarType::Int;
    this->stepValue = stepValue;
    this->minValue = minValue;
    this->maxValue = maxValue;
    KeepInInt32();
  }

  // A Uint32 is shown and set through the Int32 slider (ModConfigVarInt32, see ToConfigVar), which reads the same
  // four bytes as an int32: every value is kept at or under INT32_MAX, so none reads back negative.
  void KeepInInt32() {
    if constexpr (std::is_same_v<T, uint32_t>) {
      constexpr uint32_t limit = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
      for (auto value : {&this->defaultValue, &this->acceptedValue, &this->requestedValue, &this->savedValue,
                         &this->minValue, &this->maxValue, &this->stepValue})
        *value = std::min(*value, limit);
    }
  }

  T minValue;
  T maxValue;
  T stepValue;
};

template <typename T> struct RuntimeVariableList : public RuntimeVariable<uint32_t> {
  inline RuntimeVariableList(CScriptedDataProperty *prop) : RuntimeVariable<uint32_t>(prop) {}
  inline RuntimeVariableList(CName modName, CName className, CName propertyName, CName displayName, CName description, uint32_t order,
                             uint32_t defaultValue)
      : RuntimeVariable<uint32_t>(modName, className, propertyName, displayName, description, order, defaultValue) {
  }
  T value;
  RED4ext::DynArray<T> values;
  RED4ext::DynArray<RED4ext::CName> displayValues;
};

struct RuntimeVariableBool : RuntimeVariable<bool> {
  inline RuntimeVariableBool(CScriptedDataProperty *prop) : RuntimeVariable<bool>(prop) {
    this->type = RED4ext::user::EConfigVarType::Bool;
  }
  inline RuntimeVariableBool(CName modName, CName className, CName propertyName, CName displayName, CName description, uint32_t order,
                             bool defaultValue)
      : RuntimeVariable<bool>(modName, className, propertyName, displayName, description, order, defaultValue) {
    this->type = RED4ext::user::EConfigVarType::Bool;
  }
};

struct RuntimeVariableKeyBinding : RuntimeVariable<EInputKey> {
  inline RuntimeVariableKeyBinding(CScriptedDataProperty *prop) : RuntimeVariable<EInputKey>(prop) {
    this->type = RED4ext::user::EConfigVarType::Name;
  }
  inline RuntimeVariableKeyBinding(CName modName, CName className, CName propertyName, CName displayName, CName description, uint32_t order,
                             EInputKey defaultValue)
      : RuntimeVariable<EInputKey>(modName, className, propertyName, displayName, description, order, defaultValue) {
    this->type = RED4ext::user::EConfigVarType::Name;
  }
};

struct RuntimeVariableName : RuntimeVariable<CName> {
  inline RuntimeVariableName(CScriptedDataProperty *prop) : RuntimeVariable<CName>(prop) {
    this->type = RED4ext::user::EConfigVarType::Name;
  }
  inline RuntimeVariableName(CName modName, CName className, CName propertyName, CName displayName, CName description, uint32_t order,
                             CName defaultValue)
      : RuntimeVariable<CName>(modName, className, propertyName, displayName, description, order, defaultValue) {
    this->type = RED4ext::user::EConfigVarType::Name;
  }
};

// A String property: free text the player types into the page's text row. Its user.ini value is quoted and escaped
// (StringText.hpp), so the base constructors' plain read is replaced by ReadSaved. maxLength (characters) is
// ModSettings.maxLength, or maxValue.u32 from the C++ API, kMaxLength when unset and at most kMaxLengthCap: the
// longest text, escaped, still fits one line of the INI reader (INI_MAX_LINE, 4096 bytes).
struct RuntimeVariableString : RuntimeVariable<CString> {
  static constexpr uint32_t kMaxLength = 256;
  static constexpr uint32_t kMaxLengthCap = 1000;

  inline RuntimeVariableString(CScriptedDataProperty *prop) : RuntimeVariable<CString>(prop) {
    this->type = RED4ext::user::EConfigVarType::Name;
    uint32_t length = 0;
    prop->ReadProperty("ModSettings.maxLength", &length);
    SetMaxLength(length);
    defaultValue = CString(TruncateUtf8(defaultValue.c_str(), maxLength).c_str());
    ReadSaved();
  }
  inline RuntimeVariableString(CName modName, CName className, CName propertyName, CName displayName, CName description,
                               uint32_t order, const char *defaultText, uint32_t length)
      : RuntimeVariable<CString>(modName, className, propertyName, displayName, description, order, CString()) {
    this->type = RED4ext::user::EConfigVarType::Name;
    SetMaxLength(length);
    defaultValue = CString(TruncateUtf8(defaultText ? defaultText : "", maxLength).c_str());
    LoadValue(&defaultValue);
    ReadSaved();
  }

  // the saved text, unescaped and cut to maxLength, when user.ini has one
  void ReadSaved() {
    CString saved;
    if (ModSettings::GetSettingString(this->className, this->name, &saved)) {
      CString text(TruncateUtf8(UnescapeIniString(saved.c_str()), maxLength).c_str());
      LoadValue(&text);
    }
  }

  void SetMaxLength(uint32_t length) {
    maxLength = length == 0 ? kMaxLength : (length > kMaxLengthCap ? kMaxLengthCap : length);
  }

  uint32_t maxLength = kMaxLength;
};

// i don't think these will matter here
// RED4EXT_ASSERT_SIZE(RuntimeVariableBool, 0x4E);
// RED4EXT_ASSERT_OFFSET(RuntimeVariable<bool>, acceptedValue, 0x48);
// RED4EXT_ASSERT_OFFSET(RuntimeVariable<bool>, defaultValue, 0x49);
// RED4EXT_ASSERT_OFFSET(RuntimeVariable<bool>, requestedValue, 0x4A);
// RED4EXT_ASSERT_OFFSET(RuntimeVariable<bool>, savedValue, 0x4B);
// char (*__kaboom)[offsetof(RuntimeVariableBool, acceptedValue)] = 1;

template <> inline RuntimeVariableRange<float>::RuntimeVariableRange(CScriptedDataProperty *prop) : RuntimeVariable(prop) {
  this->type = RED4ext::user::EConfigVarType::Float;
  prop->ReadProperty("ModSettings.step", &this->stepValue, 0.05f);
  prop->ReadProperty("ModSettings.min", &this->minValue, 0.0f);
  prop->ReadProperty("ModSettings.max", &this->maxValue, 1.0f);
}

template <> inline RuntimeVariableRange<float>::RuntimeVariableRange(CName modName, CName className, CName propertyName, CName displayName, CName description, uint32_t order,
                             float defaultValue, float stepValue, float minValue, float maxValue)
      : RuntimeVariable<float>(modName, className, propertyName, displayName, description, order, defaultValue) {
    this->type = RED4ext::user::EConfigVarType::Float;
    this->stepValue = stepValue;
    this->minValue = minValue;
    this->maxValue = maxValue;
  }

template <> inline void __fastcall RuntimeVariable<bool>::GetValueToWrite(char *value) {
  sprintf(value, "%d", acceptedValue);
}

template <> inline void __fastcall RuntimeVariable<int32_t>::GetValueToWrite(char *value) {
  sprintf(value, "%d", acceptedValue);
}

template <> inline void __fastcall RuntimeVariable<uint32_t>::GetValueToWrite(char *value) {
  sprintf(value, "%d", acceptedValue);
}

template <> inline void __fastcall RuntimeVariable<float>::GetValueToWrite(char *value) {
  sprintf(value, "%f", acceptedValue);
}

// unused (user.ini is written by ModVariable's operator<<, which escapes text); a text can be longer than any
// fixed buffer a caller would pass, so it writes nothing
template <> inline void __fastcall RuntimeVariable<CString>::GetValueToWrite(char *value) {
  value[0] = '\0';
}

template <> inline void __fastcall RuntimeVariable<EInputKey>::GetValueToWrite(char *value) {
  sprintf(value, "%u", acceptedValue);
}

// not suppported in the UI yet
template <> inline void __fastcall RuntimeVariable<CName>::GetValueToWrite(char *value) {
  sprintf(value, "%s", acceptedValue.ToString());
}

struct RuntimeVariableEnum : public RuntimeVariableList<int32_t> {
  RuntimeVariableEnum(CScriptedDataProperty *prop) : RuntimeVariableList<int32_t>(prop) {
    this->type = RED4ext::user::EConfigVarType::IntList;

    values = RED4ext::DynArray<int32_t>(new RED4ext::Memory::DefaultAllocator());
    displayValues = RED4ext::DynArray<RED4ext::CName>(new RED4ext::Memory::DefaultAllocator());

    auto e = RED4ext::CRTTISystem::Get()->GetEnumByScriptName(prop->type->name);
    if (e) {
      const auto displayValuesPrefix = RED4ext::FNV1a64("ModSettings.displayValues.");

      for (const auto &value : e->hashList) {
        const auto displayValueAttr = RED4ext::FNV1a64(value.ToString(), displayValuesPrefix);
        const auto displayValue = prop->attributes.Get(displayValueAttr);
        if (displayValue) {
          RED4ext::CNamePool::Add(displayValue->c_str());
          displayValues.EmplaceBack(displayValue->c_str());
        } else {
          displayValues.EmplaceBack(value);
        }
      }

      for (const auto &value : e->valueList) {
        values.EmplaceBack((int32_t)value);
      }

      bitfield.listHasDisplayValues = true;
    }
  }

  // A list registered from C++ (AddVariable with an enum type's name, ModSettings.hpp): the enum's values in order,
  // each shown as the localization key <displayName>-<value name>. The value is the index into them. The saved text is
  // a value's name (as ModVariable::Write writes it) or an index, and a Bool saved before under the name (false or
  // true, as Write writes a Bool; or 0 or 1) reads as the first or second value.
  RuntimeVariableEnum(CName modName, CName className, CName propertyName, CName displayName, CName description,
                      uint32_t order, uint32_t defaultIndex, const RED4ext::CEnum *e)
      : RuntimeVariableList<int32_t>(modName, className, propertyName, displayName, description, order, defaultIndex) {
    this->type = RED4ext::user::EConfigVarType::IntList;
    values = RED4ext::DynArray<int32_t>(new RED4ext::Memory::DefaultAllocator());
    displayValues = RED4ext::DynArray<RED4ext::CName>(new RED4ext::Memory::DefaultAllocator());
    const std::string prefix = std::string(displayName.ToString()) + "-";
    for (const auto &value : e->hashList)
      displayValues.EmplaceBack(RED4ext::CNamePool::Add((prefix + value.ToString()).c_str()));
    for (const auto &value : e->valueList)
      values.EmplaceBack((int32_t)value);
    bitfield.listHasDisplayValues = true;

    uint32_t index = defaultIndex < values.size ? defaultIndex : 0;
    CString saved;
    if (ModSettings::GetSettingString(className, propertyName, &saved)) {
      std::vector<std::string> names;
      for (const auto &value : e->hashList)
        names.emplace_back(value.ToString());
      index = EnumIndexFromText(saved.c_str(), names, index);
    }
    LoadValue(&index);
  }
};

} // namespace ModSettings