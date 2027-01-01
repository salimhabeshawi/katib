#include "filemgr.hxx"
#include <cstdint>
#include <cstdlib>

FileMgr::FileMgr(const char* filename, const char*) {
  if (const auto* data = reinterpret_cast<const std::string_view*>(std::strtoull(filename, nullptr, 16)))
    rest = *data;
}

std::string FileMgr::name(const std::string_view* data) {
  static const char digits[] = "0123456789abcdef";
  std::string s;
  for (auto n = reinterpret_cast<std::uintptr_t>(data); n; n >>= 4)
    s.insert(s.begin(), digits[n & 15]);
  return s;
}

bool FileMgr::getline(std::string& dest) {
  if (rest.empty())
    return false;
  const size_t end = rest.find('\n');
  dest.assign(rest.substr(0, end));
  rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
  ++linenum;
  return true;
}
