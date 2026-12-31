/* Replaces Hunspell's own file reader, so that dictionaries can come from memory.
   Part of Katib, not of Hunspell. `filename` is the address of a std::string_view,
   written as a hexadecimal number. */
#ifndef FILEMGR_HXX_
#define FILEMGR_HXX_

#include <string>
#include <string_view>

class FileMgr {
  std::string_view rest;
  int linenum = 0;

 public:
  FileMgr(const char* filename, const char* key = nullptr);
  FileMgr(const FileMgr&) = delete;
  FileMgr& operator=(const FileMgr&) = delete;
  static std::string name(const std::string_view* data);
  bool getline(std::string& dest);
  int getlinenum() { return linenum; }
};
#endif
