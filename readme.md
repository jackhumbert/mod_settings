# Mod Settings

[![](https://byob.yarr.is/jackhumbert/mod_settings/cp_version)](https://github.com/jackhumbert/mod_settings/actions/workflows/build.yaml)

![Wt2Z4fgfQT](https://user-images.githubusercontent.com/141431/223482953-f7860657-62dd-4cc9-90ea-e099edfa1691.jpg)

## Installation

[Get the latest release here](https://github.com/jackhumbert/mod_settings/releases) - `packed-v*.zip` in the release contains all of the requirements listed below at their most up-to-date versions (at the time of release). Simply extract it and copy the contents in your game's installation folder.

If you want to install the mod outside of a release (not recommended), the `build/` folder in the repo contains all of the mod-specific files that you can drag into your game's installation folder.

## Configuration

Configuration is done through redscript classes. [See one example here](https://github.com/jackhumbert/in_world_navigation/blob/main/src/redscript/in_world_navigation/InWorldNavigation.reds). Variable & class names are limited to 1024 characters.

## Listen for changes

In Redscript, you can register the class (where you have your mod variables defined) as a listener to changes made in Mod Settings:

```swift
ModSettings.RegisterListenerToClass(this);
...
ModSettings.UnregisterListenerToClass(this);
```

The default values & runtime values will then be updated when settings are changed.

You can also listen to things globally via:

```swift
ModSettings.RegisterListenerToModifications(this);
```

Which will fire callbacks that must be named/look like this:

```swift
public cb func OnModVariableChangeRequested(groupPath: CName, varName: CName) -> Void { }
public cb func OnModVariableChangeAccepted(groupPath: CName, varName: CName) -> Void { }
public cb func OnModSettingsChange() -> Void { }
```

`groupPath` is equal to `/mods/[ModName]/[ModClass]`, and `varName` is equal to the variable name.


## Keybinding Configuration

Specify an .xml file to be processed by Input Loader like, defining a `overridableUI` attribute in a button inside of a mapping:

```xml
<?xml version="1.0"?>
<bindings>
    <context name="VehicleDriveBase" append="true">
        <action name="TestModAction" map="TestModMap"/>
    </context>
    <mapping name="TestModMap" type="Button" >
        <button id="IK_A" overridableUI="MyModTestButton" />
    </mapping>
</bindings>
```

On the redscript side, define a variable using the `overridableUI` value as the name in a class (any class) for your mod like this:

```swift
@runtimeProperty("ModSettings.mod", "Test mod")
public let MyModTestButton: EInputKey = EInputKey.IK_A;
```

You can then listen for your action when the context you specified in the .xml is active:

```swift
player.RegisterInputListener(this, n"TestModAction");
```

And respond to it with a callback: 

```swift
protected cb func OnAction(action: ListenerAction, consumer: ListenerActionConsumer) -> Bool { 
  if Equals(ListenerAction.GetName(action), n"TestModAction") {
    ...
  }
}
```

## Advanced Configuration for Enums

```swift
enum ModSetting {
  OptionA = 0,
  OptionB = 1,
  OptionC = 2
}

class ModSettings {
  @runtimeProperty("ModSettings.mod", "Mod")
  @runtimeProperty("ModSettings.displayName", "UI-ModSetting-Label")
  @runtimeProperty("ModSettings.displayValues.OptionA", "UI-ModSetting-OptionA")
  @runtimeProperty("ModSettings.displayValues.OptionB", "Fixed Option B")
  public let setting: ModSetting = ModSetting.OptionA;
}
```

This example will produce the following results for enum values:

| Enum Value | Display Value |
| --- | --- |
| `OptionA` | Localized text `GetLocalizedText("UI-ModSetting-OptionA")`  |
| `OptionB` | Fixed text `"Fixed Option B"`  |
| `OptionC` | Value name `"OptionC"`  |

## Text Settings

A `String` setting is free text the player types into its row, such as a host name or a URL:

```swift
class MyModSettings {
  @runtimeProperty("ModSettings.mod", "My Mod")
  @runtimeProperty("ModSettings.displayName", "UI-MyMod-Host")
  @runtimeProperty("ModSettings.description", "UI-MyMod-Host-Description")
  @runtimeProperty("ModSettings.maxLength", "64")
  public let host: String = "http://192.168.0.91:11434";
}
```

- Clicking the row (or select on a controller) types into it. Each change marks the row modified, and it is applied and saved with the rest of the page. Back while typing puts the text from before back; clicking elsewhere keeps it. On Windows in Japanese, Korean or Chinese, the game's IME dialog takes the text.
- `ModSettings.maxLength` is the most characters it takes: 256 when it is left out, at most 1000. A longer default or saved text is cut to it.
- In `user.ini` the text is written quoted, with `\\`, `\"`, `\n`, `\r`, `\t` and `\;` escaped. A value written by hand without quotes is read as it is.
- A text that is still the default is not saved, so editing the default in the script keeps working until the player sets another text. Anything else the player types is saved as plain text in `user.ini` and `user.ini.bak`, which players share when asking for help: do not use a text setting for a password or an API key.
- From script, `ModConfigVarString` has `GetValue`, `SetValue`, `GetDefaultValue` and `GetMaxLength`.
- From C++ (`AddVariable`, `ApiVersion()` 2 or later), the type is `"String"`, `defaultValue.str` the default text and `maxValue.u32` the length limit. A callback gets the text as `value.str`, valid only during the call.


## Requirements

* [RED4ext](https://github.com/WopsS/RED4ext)
* [Redscript](https://github.com/jac3km4/redscript)

_For the mod to work with REDmod deployments, the following mod is required:_
* [cybercmd](https://github.com/jac3km4/cybercmd)

## Compatibility

If the Mod Settings entry is missing from the pause menu, check `r6/logs/redscript_rCURRENT.log` first. When any redscript mod fails to compile (usually `UNRESOLVED_REF`, with the offending file named), the game drops every script mod, Mod Settings included. The other common cause is a mod manager that never deployed `red4ext/plugins/mod_settings/`.

Mods reported alongside a missing menu or crashes on game 2.5, checked against Mod Settings 0.2.27:

| Mod | Verdict |
| --- | --- |
| [ReFRACT](https://www.nexusmods.com/cyberpunk2077/mods/34858) | No conflict with 1.5.0 (built for 2.5): tested in game, the entry shows, its page opens and Apply works. ReFRACT is a RED4ext plugin that uses Mod Settings for its options; 1.4.0 and older were built for 2.31 and their author expected them to break on 2.5. Update ReFRACT. |
| [Blur Begone](https://www.nexusmods.com/cyberpunk2077/mods/8105) | No conflict with 2.6.0 (built for 2.5): tested in game together with ReFRACT. Since 2.0.0 it is a RED4ext plugin with Mod Settings options, and 2.5.0 and older were built for 2.31. The 1.x versions were mesh and material replacer archives. Update Blur Begone, and update it together with ReFRACT. |
| [Better Vehicle First Person](https://www.nexusmods.com/cyberpunk2077/mods/2202) | No overlap: it is a Cyber Engine Tweaks Lua mod with no redscript, archives or RED4ext parts, so it cannot hide the menu. It has not been updated since 2024 and is reported to crash 2.5 by itself. Remove it, or switch to a maintained replacement. |

## Development

Running `tools/ModStngs.1sc` on `mod_settings_main.inkwidget` will toggle between using a custom class (`ModStngs` replacing `Settings` in `SettingsMainGameController` and `SettingsSelectorController*`) so the file can be opened & edited in Wolvenkit. If you keep the file open in Wolvenkit, you won't need to convert back, and only run the script after you've saved it in Wolvenkit, before packing.

## Bugs

If you come across something that doesn't work quite right, or interferes with another mod, [search for or create an issue!](https://github.com/jackhumbert/mod_settings/issues) I have a lot of things on a private TODO list still, but can start to move things to Github issues.

Special thanks to @psiberx for [Codeware Lib](https://github.com/psiberx/cp2077-codeware/), [InkPlayground Demo](https://github.com/psiberx/cp2077-playground), and Redscript & CET examples on Discord, @WopsS for [RED4ext](https://github.com/WopsS/RED4ext), @jac3km4 for [Redscript toolkit](https://github.com/jac3km4/redscript), @yamashi for [CET](https://github.com/yamashi/CyberEngineTweaks), @rfuzzo & team (especially @seberoth!) for [WolvenKit](https://github.com/WolvenKit/WolvenKit), and all of them for being helpful on Discord.
