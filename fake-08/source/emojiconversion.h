#pragma once
#include <string>
#include <string_view>

struct charset
{
    static std::string utf8_to_pico8(std::string const &str);
    static std::string pico8_to_utf8(std::string const &str);
    static std::string upper_to_emoji(std::string str);
};
