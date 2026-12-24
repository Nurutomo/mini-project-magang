#pragma once

#include <string>
#include <vector>

inline bool parseSerialTokens(const std::string &line, std::vector<std::string> &tokens) {
  tokens.clear();
  for (size_t pos = 0; pos < line.size();) {
    while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) ++pos;
    if (pos == line.size()) break;
    std::string token;
    if (line[pos] == '"') {
      ++pos;
      bool closed = false;
      while (pos < line.size()) {
        const char ch = line[pos++];
        if (ch == '"') { closed = true; break; }
        if (ch == '\\') {
          if (pos == line.size()) return false;
          const char escaped = line[pos++];
          if (escaped != '"' && escaped != '\\') return false;
          token += escaped;
        } else {
          if (static_cast<unsigned char>(ch) < 0x20 || static_cast<unsigned char>(ch) == 0x7F) return false;
          token += ch;
        }
      }
      if (!closed || (pos < line.size() && line[pos] != ' ' && line[pos] != '\t')) return false;
    } else {
      while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') {
        if (line[pos] == '"' || line[pos] == '\\') return false;
        token += line[pos++];
      }
    }
    tokens.push_back(token);
  }
  return true;
}
