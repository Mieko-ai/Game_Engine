// StyleParser.h
#pragma once
#include <string>
#include <unordered_map>
#include <variant>
#include <optional>
#include <fstream>
#include <sstream>
#include <cctype>
#include <stdexcept>
#include <cstdint>   // für uint8_t


struct ColorRGBA8 { uint8_t r=255, g=255, b=255, a=255; };

using StyleValue = std::variant<int, float, bool, std::string, ColorRGBA8>;
using StyleMap   = std::unordered_map<std::string, StyleValue>;

namespace detail {
    inline std::string trim(std::string s){
        auto issp=[](int c){ return std::isspace(c) || c == '\r'; };
        while(!s.empty() && issp(s.front())) s.erase(s.begin());
        while(!s.empty() && issp(s.back()))  s.pop_back();
        return s;
    }
    inline void stripComment(std::string& s){
        auto p = s.find("//"); if(p!=std::string::npos) s.resize(p);
        p = s.find('#');
        // '#' am Zeilenanfang als Kommentar; innerhalb von Werten nicht schneiden
        if(p==0) s.clear();
    }
    inline bool ieq(const std::string& a, const std::string& b){
        if(a.size()!=b.size()) return false;
        for(size_t i=0;i<a.size();++i) if(std::tolower(a[i])!=std::tolower(b[i])) return false;
        return true;
    }
    inline bool isInteger(const std::string& s){
        if(s.empty()) return false;
        size_t i= (s[0]=='-'||s[0]=='+')?1:0;
        if(i>=s.size()) return false;
        for(; i<s.size(); ++i) if(!std::isdigit(s[i])) return false;
        return true;
    }
    inline bool isFloat(const std::string& s){
        bool dot=false, digit=false;
        size_t i=(s[0]=='-'||s[0]=='+')?1:0;
        for(; i<s.size(); ++i){
            if(std::isdigit(s[i])) { digit=true; continue; }
            if(s[i]=='.' && !dot) { dot=true; continue; }
            return false;
        }
        return digit && dot;
    }
    inline std::optional<ColorRGBA8> parseHexColor(std::string hex) {
        // Entferne optionales '#' oder '0x'
        if (hex.rfind("0x", 0) == 0 || hex.rfind("0X", 0) == 0)
            hex = hex.substr(2);
        else if (!hex.empty() && hex[0] == '#')
            hex = hex.substr(1);

        // Prüfe Länge
        if (hex.size() != 6 && hex.size() != 8)
            return std::nullopt;

        auto hx = [&](const std::string& two) -> uint8_t {
            try {
                return static_cast<uint8_t>(std::stoul(two, nullptr, 16));
            } catch (...) {
                return 0; // Rückfall, falls was komisch ist
            }
        };

        if (hex.size() == 6) {
            return ColorRGBA8{
                hx(hex.substr(0, 2)),
                hx(hex.substr(2, 2)),
                hx(hex.substr(4, 2)),
                255
            };
        }

        return ColorRGBA8{
            hx(hex.substr(0, 2)),
            hx(hex.substr(2, 2)),
            hx(hex.substr(4, 2)),
            hx(hex.substr(6, 2))
        };
    }


} // namespace detail

struct StyleParser {
    static StyleMap parseString(const std::string& text){
        StyleMap map;
        std::istringstream in(text);
        std::string line;
        size_t lineno=0;
        while(std::getline(in, line)){
            ++lineno;
            detail::stripComment(line);
            line = detail::trim(line);
            if(line.empty()) continue;
            // Muss mit ';' enden
            if(line.back()!=';') throw std::runtime_error("Style: fehlendes ';' in Zeile "+std::to_string(lineno));
            line.pop_back(); // ';' weg
            auto colon = line.find(':');
            if(colon==std::string::npos) throw std::runtime_error("Style: fehlender ':' in Zeile "+std::to_string(lineno));
            std::string key = detail::trim(line.substr(0, colon));
            std::string val = detail::trim(line.substr(colon+1));
            if(key.empty() || val.empty()) continue;

            // bool
            if(detail::ieq(val,"true"))  { map[key]=true;  continue; }
            if(detail::ieq(val,"false")) { map[key]=false; continue; }

            // color explizit (Hex) oder heuristisch per Schlüsselname
            if(auto c = detail::parseHexColor(val); c.has_value()){
                map[key]=*c;
                continue;
            }

            // Zahl (Float vor Int probieren? hier: Float wenn Punkt enthalten)
            if(detail::isFloat(val))  { map[key]=std::stof(val); continue; }
            if(detail::isInteger(val)){ map[key]=std::stoi(val); continue; }

            // String/Identifier
            map[key]=val;
        }
        return map;
    }

    static StyleMap parseFile(const std::string& filepath){
        std::ifstream f(filepath);
        if(!f) throw std::runtime_error("Style: Datei nicht gefunden: "+filepath);
        std::ostringstream ss; ss << f.rdbuf();
        return parseString(ss.str());
    }

    template<typename T>
    static std::optional<T> get(const StyleMap& m, const std::string& k){
        auto it = m.find(k);
        if(it==m.end()) return std::nullopt;
        if(auto p = std::get_if<T>(&it->second)) return *p;
        return std::nullopt;
    }
};
