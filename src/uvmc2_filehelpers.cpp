// uvmc2_filehelpers.cpp — SD-card backed filehelpers & no-op logger for fake-08 on UVMC2
#include <string>
#include <vector>
#include <cstring>
#include <cstdlib>

#include "filehelpers.h"
#include "logger.h"

extern "C" {
#include "uvm2_sd.h"
}

static unsigned char *alloc_sd_buf(uint32_t &cap) {
    cap = 32768;
    unsigned char *p = static_cast<unsigned char *>(std::malloc(cap));
    if (!p) {
        cap = 16384;
        p = static_cast<unsigned char *>(std::malloc(cap));
    }
    return p;
}

static std::string normalize_sd_path(const std::string &filename) {
    if (!filename.empty() && filename[0] == '/') {
        return filename.substr(1);
    }
    return filename;
}

std::string get_file_contents(std::string filename) {
    uint32_t cap = 0;
    unsigned char *buf = alloc_sd_buf(cap);
    if (!buf) return "";
    std::string p = normalize_sd_path(filename);
    uint32_t n = uvm2_sd_read(p.c_str(), buf, cap);
    std::string res = (n > 0) ? std::string(reinterpret_cast<const char *>(buf), n) : "";
    std::free(buf);
    return res;
}

std::vector<char> get_file_as_buffer(std::string filename) {
    uint32_t cap = 0;
    unsigned char *buf = alloc_sd_buf(cap);
    if (!buf) return {};
    std::string p = normalize_sd_path(filename);
    uint32_t n = uvm2_sd_read(p.c_str(), buf, cap);
    std::vector<char> res;
    if (n > 0) {
        res.assign(reinterpret_cast<const char *>(buf),
                   reinterpret_cast<const char *>(buf) + n);
    }
    std::free(buf);
    return res;
}

std::string get_first_four_chars(std::string filename) {
    unsigned char hdr[4] = {0, 0, 0, 0};
    std::string p = normalize_sd_path(filename);
    uint32_t n = uvm2_sd_read_from(p.c_str(), hdr, 4, 0);
    if (n < 4) return "";
    return std::string(reinterpret_cast<const char *>(hdr), 4);
}

std::string getDirectory(const std::string &fname) {
    size_t pos = fname.find_last_of("\\/");
    return (pos == std::string::npos) ? "" : fname.substr(0, pos + 1);
}

bool hasEnding(std::string const &fullString, std::string const &ending) {
    if (fullString.length() < ending.length()) return false;
    size_t off = fullString.length() - ending.length();
    for (size_t i = 0; i < ending.length(); i++) {
        char a = fullString[off + i];
        char b = ending[i];
        if (a >= 'A' && a <= 'Z') a = char(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = char(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool isCartFile(std::string const &fullString) {
    return hasEnding(fullString, ".p8") || hasEnding(fullString, ".p8.png");
}

bool isCPostFile(std::string const &fullString) {
    return hasEnding(fullString, ".p8.rom");
}

bool isHiddenFile(std::string const &fullString) {
    return !fullString.empty() && fullString[0] == '.';
}

bool isAbsolutePath(std::string const &path) {
    return !path.empty() && path[0] == '/';
}

std::string getFileExtension(std::string const &path) {
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return "";
    return path.substr(dot);
}

// Fast no-op logger (saves 2 KB SRAM and avoids SD stalls during gameplay)
void Logger_Initialize(const char *) {}
void Logger_Exit() {}
void Logger_LogOutput(const char *, size_t, const char *, ...) {}
void Logger_Write(const char *, ...) {}
void Logger_WriteUnformatted(const char *) {}
