// A String variable's text in user.ini (StringText.hpp): escaping survives the INI reader's comments, trimming and
// continuation lines, hand-written values read as they are, and the length limit counts characters.
#include "Check.hpp"

#include "StringText.hpp"

using namespace ModSettings;

TEST(string_text_round_trips) {
  for (const std::string text : {"", "plain", "http://192.168.0.91:11434", "  spaced  ", "a ; b;c", "say \"hi\"",
                                 "back\\slash", "two\nlines\r\n", "tab\there", "\\n is not a newline", "日本語のテキスト"}) {
    CHECK(UnescapeIniString(EscapeIniString(text)) == text);
  }
}

TEST(string_text_escaped_value_has_nothing_the_reader_eats) {
  const auto value = EscapeIniString("  a ; b\nc  ");
  CHECK(value == "\"  a \\; b\\nc  \"");
  CHECK(value.find('\n') == std::string::npos);
  CHECK(value.find(" ;") == std::string::npos); // every ';' is escaped, so no inline comment starts
}

TEST(string_text_unquoted_values_read_as_written) {
  CHECK(UnescapeIniString("http://host:1234") == "http://host:1234");
  CHECK(UnescapeIniString("\"") == "\"");
  CHECK(UnescapeIniString("\"half") == "\"half");
  CHECK(UnescapeIniString("\"\"") == "");
}

TEST(string_text_unknown_escape_keeps_the_character) {
  CHECK(UnescapeIniString("\"\\q\"") == "q");
  CHECK(UnescapeIniString("\"end\\\"") == "end\\"); // a lone backslash before the closing quote stays
}

TEST(string_text_truncate_counts_characters) {
  CHECK(TruncateUtf8("abcdef", 3) == "abc");
  CHECK(TruncateUtf8("abc", 3) == "abc");
  CHECK(TruncateUtf8("abc", 0) == "abc");
  CHECK(TruncateUtf8("日本語テキスト", 3) == "日本語"); // 3 bytes each: never cut inside one
  CHECK(TruncateUtf8("aé日", 2) == "aé");
}
