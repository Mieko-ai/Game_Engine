// Minimaler JSON-Lexer + Parser.
// Erzeugt einen einfachen Node-Baum, der dann kontextspezifisch
// zu einer StyleMap abgeflacht werden kann.
#pragma once
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cctype>

namespace json {

// ─── Token ──────────────────────────────────────────────────────────────────

enum class TT { LBrace, RBrace, LBracket, RBracket, Colon, Comma,
                Str, Num, Bool, Null, Eof };

struct Token { TT type; std::string text; };

// ─── Lexer ──────────────────────────────────────────────────────────────────

inline std::vector<Token> lex(const std::string& src) {
    std::vector<Token> out;
    size_t i = 0;
    auto skip = [&]{ while (i < src.size() && std::isspace((unsigned char)src[i])) ++i; };
    while (i < src.size()) {
        skip();
        if (i >= src.size()) break;
        char c = src[i];
        if      (c=='{') { out.push_back({TT::LBrace,   "{"});  ++i; }
        else if (c=='}') { out.push_back({TT::RBrace,   "}"});  ++i; }
        else if (c=='[') { out.push_back({TT::LBracket, "["}); ++i; }
        else if (c==']') { out.push_back({TT::RBracket, "]"}); ++i; }
        else if (c==':') { out.push_back({TT::Colon,    ":"});  ++i; }
        else if (c==',') { out.push_back({TT::Comma,    ","});  ++i; }
        else if (c=='"') {
            ++i;
            std::string s;
            while (i < src.size() && src[i] != '"') {
                if (src[i]=='\\' && i+1<src.size()) {
                    ++i;
                    switch (src[i]) {
                        case '"': s+='"'; break; case '\\': s+='\\'; break;
                        case '/': s+='/'; break; case 'n':  s+='\n'; break;
                        case 't': s+='\t'; break; default: s+=src[i]; break;
                    }
                } else s += src[i];
                ++i;
            }
            if (i<src.size()) ++i;
            out.push_back({TT::Str, s});
        }
        else if (c=='t') { out.push_back({TT::Bool,"true"});  i+=4; }
        else if (c=='f') { out.push_back({TT::Bool,"false"}); i+=5; }
        else if (c=='n') { out.push_back({TT::Null,"null"});  i+=4; }
        else if (c=='-' || std::isdigit((unsigned char)c)) {
            size_t s = i;
            if (src[i]=='-') ++i;
            while (i<src.size() && (std::isdigit((unsigned char)src[i]) ||
                   src[i]=='.' || src[i]=='e' || src[i]=='E' ||
                   src[i]=='+' || src[i]=='-')) ++i;
            out.push_back({TT::Num, src.substr(s, i-s)});
        }
        else ++i;
    }
    out.push_back({TT::Eof, ""});
    return out;
}

// ─── AST Node ───────────────────────────────────────────────────────────────

struct Node {
    enum class Kind { Null, Bool, Num, Str, Array, Object };
    Kind kind = Kind::Null;
    bool   b  = false;
    double n  = 0.0;
    std::string s;
    std::vector<std::shared_ptr<Node>>             arr;
    std::map<std::string, std::shared_ptr<Node>>   obj; // ordered map → deterministisch
};

using NodePtr = std::shared_ptr<Node>;

// ─── Parser ─────────────────────────────────────────────────────────────────

struct Parser {
    std::vector<Token> toks;
    size_t pos = 0;

    const Token& cur() const { return pos < toks.size() ? toks[pos] : toks.back(); }
    void adv() { if (pos < toks.size()) ++pos; }

    NodePtr parseVal() {
        auto& t = cur();
        if (t.type == TT::LBrace)   return parseObj();
        if (t.type == TT::LBracket) return parseArr();
        if (t.type == TT::Str) {
            auto n = std::make_shared<Node>(); n->kind=Node::Kind::Str; n->s=t.text; adv(); return n;
        }
        if (t.type == TT::Num) {
            auto n = std::make_shared<Node>(); n->kind=Node::Kind::Num;
            n->n = std::stod(t.text); n->s = t.text; adv(); return n;
        }
        if (t.type == TT::Bool) {
            auto n = std::make_shared<Node>(); n->kind=Node::Kind::Bool;
            n->b = (t.text=="true"); adv(); return n;
        }
        adv(); return std::make_shared<Node>(); // null
    }

    NodePtr parseObj() {
        adv(); // skip {
        auto node = std::make_shared<Node>(); node->kind = Node::Kind::Object;
        while (cur().type != TT::RBrace && cur().type != TT::Eof) {
            if (cur().type == TT::Comma) { adv(); continue; }
            if (cur().type != TT::Str)  { adv(); continue; }
            std::string key = cur().text; adv();
            if (cur().type == TT::Colon) adv();
            node->obj[key] = parseVal();
        }
        adv(); // skip }
        return node;
    }

    NodePtr parseArr() {
        adv(); // skip [
        auto node = std::make_shared<Node>(); node->kind = Node::Kind::Array;
        while (cur().type != TT::RBracket && cur().type != TT::Eof) {
            if (cur().type == TT::Comma) { adv(); continue; }
            node->arr.push_back(parseVal());
        }
        adv(); // skip ]
        return node;
    }
};

// ─── Öffentliche API ────────────────────────────────────────────────────────

inline NodePtr parseString(const std::string& text) {
    Parser p; p.toks = lex(text);
    return p.parseVal();
}

inline NodePtr parseFile(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("JsonParser: Datei nicht gefunden: " + path);
    std::ostringstream ss; ss << f.rdbuf();
    return parseString(ss.str());
}

} // namespace json