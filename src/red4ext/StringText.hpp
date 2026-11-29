#pragma once

// A String variable's text in user.ini (RuntimeVariableString), kept apart from the engine types so tests/ can link
// it without the game.
//
// The INI reader (INIReader.h) trims a value's leading and trailing spaces, starts a comment at a ';' that follows a
// space anywhere in the value, quotes or not, and reads an indented next line as a continuation. So a text is written
// quoted, with \\, \", \n, \r, \t and \; escaped: the quotes keep its spaces and \; hides every ';' from the reader.
// Reading takes a quoted value back through the escapes, and an unquoted one (written by hand) as it is.

#include <cstddef>
#include <cstdint>
#include <string>

namespace ModSettings {

// aText as a quoted user.ini value
inline std::string EscapeIniString(const std::string &aText) {
  std::string out = "\"";
  for (const char c : aText) {
    switch (c) {
    case '\\': out += "\\\\"; break;
    case '"': out += "\\\""; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    case ';': out += "\\;"; break;
    default: out += c;
    }
  }
  return out + "\"";
}

// The text a user.ini value stands for: a quoted value through its escapes (an unknown escape keeps its character),
// anything else as it is
inline std::string UnescapeIniString(const std::string &aValue) {
  if (aValue.size() < 2 || aValue.front() != '"' || aValue.back() != '"')
    return aValue;
  std::string out;
  for (size_t i = 1; i + 1 < aValue.size(); i++) {
    char c = aValue[i];
    if (c == '\\' && i + 2 < aValue.size()) {
      c = aValue[++i];
      switch (c) {
      case 'n': c = '\n'; break;
      case 'r': c = '\r'; break;
      case 't': c = '\t'; break;
      default: break; // \\, \", \; and anything else: the character itself
      }
    }
    out += c;
  }
  return out;
}

// aText cut to at most aMaxChars characters (UTF-8 code points, as inkTextInput's SetMaxChars counts them); 0 for no
// limit. A cut never splits a character.
inline std::string TruncateUtf8(const std::string &aText, uint32_t aMaxChars) {
  if (aMaxChars == 0)
    return aText;
  uint32_t chars = 0;
  for (size_t i = 0; i < aText.size(); i++) {
    if ((static_cast<unsigned char>(aText[i]) & 0xC0) != 0x80) { // a character's first byte
      if (chars == aMaxChars)
        return aText.substr(0, i);
      chars++;
    }
  }
  return aText;
}

} // namespace ModSettings
