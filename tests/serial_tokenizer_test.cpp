#include <cassert>
#include <string>
#include <vector>
#include "serial-tokenizer.h"

int main() {
  std::vector<std::string> fields;
  assert(parseSerialTokens("wifi set \"My Home WiFi\" \"p@ss word\"", fields));
  assert((fields == std::vector<std::string>{"wifi", "set", "My Home WiFi", "p@ss word"}));

  assert(parseSerialTokens("wifi set Lab p@ss", fields));
  assert((fields == std::vector<std::string>{"wifi", "set", "Lab", "p@ss"}));

  assert(parseSerialTokens("wifi enterprise \"Campus WiFi\" \"user name\" \"pass word\" \"Outer ID\"", fields));
  assert((fields == std::vector<std::string>{"wifi", "enterprise", "Campus WiFi", "user name", "pass word", "Outer ID"}));

  assert(parseSerialTokens("wifi set \"Name \\\"Quoted\\\"\" \"slash\\\\password\"", fields));
  assert((fields == std::vector<std::string>{"wifi", "set", "Name \"Quoted\"", "slash\\password"}));

  assert(!parseSerialTokens("wifi set \"unfinished name password", fields));
  assert(!parseSerialTokens("wifi set \"ssid\"trailing password", fields));
  assert(!parseSerialTokens("wifi set ssid bad\\q", fields));
}
