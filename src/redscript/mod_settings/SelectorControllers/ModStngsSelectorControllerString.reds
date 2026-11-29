// A String setting's row (ModConfigVarString): the settingsSelectorString library item, the key binding row with the
// mod.io search bar's text input in its value box. The item keeps the game's base SettingsSelectorController (label,
// hover, modified flag, description); this controller, attached at spawn (ModStngsMainGameController.SpawnOption),
// does the typing. Script classes cannot be named in the widget file, so it cannot be the item's own controller.
//
// Clicking the row (or select on a gamepad) types into it, as in the game's mod.io report form. Each change is the
// setting's requested value, so the row shows as modified and is applied and saved with the page, as other rows are.
// Back while typing puts back the text from before; a click elsewhere keeps it. On Windows in Japanese, Korean or
// Chinese the game's IME dialog takes the text instead, as the mod.io report form opens it.
public class ModStngsTextRowController extends inkLogicController {
  private let m_var: wref<ModConfigVarString>;
  private let m_page: wref<ModStngsMainGameController>;
  private let m_input: wref<inkTextInput>;
  private let m_placeholder: wref<inkText>;
  // the text when typing began, for Back
  private let m_textBefore: String;
  private let m_editing: Bool;
  // set while Refresh writes the input, whose OnTextChanged would request the same text back
  private let m_refreshing: Bool;
  private let m_imeOpen: Bool;

  public final func Setup(row: wref<inkWidget>, entry: ref<ModConfigVarString>, page: wref<ModStngsMainGameController>) -> Void {
    this.m_var = entry;
    this.m_page = page;
    let root = row as inkCompoundWidget;
    this.m_input = root.GetWidget(n"layout/container/text_input") as inkTextInput;
    this.m_placeholder = root.GetWidget(n"layout/container/placeholder") as inkText;
    if IsDefined(this.m_placeholder) {
      this.m_placeholder.SetVisible(false);
    }
    if IsDefined(this.m_input) {
      // inset from the box's frame, as the search bar's text is from its own
      this.m_input.SetMargin(new inkMargin(16.0, 0.0, 16.0, 0.0));
      this.m_input.SetMaxChars(entry.GetMaxLength());
      this.m_input.RegisterToCallback(n"OnTextChanged", this, n"OnTextChanged");
    }
    // a click lands on the input or its box (both interactive), the row's root is not
    row.RegisterToCallback(n"OnRelease", this, n"OnRowRelease");
    root.GetWidget(n"layout/container").RegisterToCallback(n"OnRelease", this, n"OnRowRelease");
    if IsDefined(this.m_input) {
      this.m_input.RegisterToCallback(n"OnRelease", this, n"OnRowRelease");
    }
    this.Refresh();
  }

  public final func IsEditing() -> Bool = this.m_editing;

  public final func GetInput() -> wref<inkTextInput> = this.m_input;

  // the input shows the setting's requested value (after Reset, Defaults or a change from script)
  public final func Refresh() -> Void {
    if !IsDefined(this.m_var) || !IsDefined(this.m_input) {
      return;
    }
    let text = this.m_var.GetValue();
    if NotEquals(this.m_input.GetText(), text) {
      this.m_refreshing = true;
      this.m_input.SetText(text);
      this.m_refreshing = false;
    }
  }

  protected cb func OnRowRelease(evt: ref<inkPointerEvent>) -> Bool {
    if evt.IsHandled() || !IsDefined(this.m_var) || this.m_var.IsDisabled() {
      return false;
    }
    if (evt.IsAction(n"click") || evt.IsAction(n"tap")) && !this.m_editing {
      this.BeginEdit();
    } else if evt.IsAction(n"unequip_item") && !this.m_editing {
      // the game's rows reset to their default on this key; so does this one
      this.m_var.RestoreDefault();
      this.Refresh();
    }
  }

  public final func BeginEdit() -> Void {
    if this.m_editing || !IsDefined(this.m_input) {
      return;
    }
    this.m_editing = true;
    this.m_textBefore = this.m_var.GetValue();
    this.m_input.RequestFocus();
    this.PlaySound(n"Button", n"OnPress");
    this.m_page.OnTextRowEditBegin(this);
    this.OpenImeIfNeeded();
  }

  // ends typing; cancel puts back the text from before
  public final func EndEdit(cancel: Bool) -> Void {
    if !this.m_editing {
      return;
    }
    this.m_editing = false;
    this.m_input.RequestUnfocus();
    if cancel {
      this.m_var.SetValue(this.m_textBefore);
      this.Refresh();
    }
    this.m_page.OnTextRowEditEnd(this);
  }

  protected cb func OnTextChanged(text: String) -> Bool {
    if this.m_refreshing || !IsDefined(this.m_var) {
      return false;
    }
    this.m_var.SetValue(this.m_input.GetText());
  }

  // the IME dialog, where the game's mod.io report form opens it on Windows: Japanese, Korean and Chinese text
  private final func OpenImeIfNeeded() -> Void {
    let platform = GetPlatformShortName();
    if NotEquals(platform, "windows") && NotEquals(platform, "windowsGDK") || this.m_imeOpen {
      return;
    }
    // the page's own settings: in the main menu there is no player to reach the settings system through
    let language = this.m_page.GetUserSettings().GetVar(n"/language", n"OnScreen") as ConfigVarListName;
    if !IsDefined(language) {
      return;
    }
    // the report form checks ja and ko; the language setting's values are jp-jp and kr-kr
    let lang = language.GetValue();
    if Equals(lang, n"jp-jp") || Equals(lang, n"ja") || Equals(lang, n"kr-kr") || Equals(lang, n"ko")
      || Equals(lang, n"zh-cn") || Equals(lang, n"zh-tw") {
      this.m_imeOpen = true;
      Modio.OpenIMEDialog(this.m_input.GetText(), this, n"OnImeResult", Cast<Int32>(this.m_var.GetMaxLength()));
    }
  }

  protected cb func OnImeResult(text: String, hasResult: Bool) -> Bool {
    this.m_imeOpen = false;
    if hasResult {
      this.m_input.SetText(Modio.SubStrByChar(text, 0, Cast<Int32>(this.m_var.GetMaxLength())));
    }
    this.EndEdit(false);
  }
}

// every path that refreshes a row (Reset, Defaults, a dependency) refreshes a text row's input too
@wrapMethod(SettingsSelectorController)
public func Refresh() -> Void {
  wrappedMethod();
  if IsDefined(this.m_SettingsEntry as ModConfigVarString) {
    let row = this.GetRootWidget().GetControllerByType(n"ModStngsTextRowController") as ModStngsTextRowController;
    if IsDefined(row) {
      row.Refresh();
    }
  }
}
