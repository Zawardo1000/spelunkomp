// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// A small JSON reader for the CPU tests (tools/v25test, tools/v30test)
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace {

struct Json {
    enum Type { Null, Num, Str, Arr, Obj } type = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    int64_t Int() const {
        return static_cast<int64_t>(num);
    }
    const Json *Get(const char *key) const {
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

struct Parser {
    const char *p;
    const char *end;
    void Ws() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) {
            p++;
        }
    }
    std::string String() {
        std::string s;
        p++; // opening quote
        while (p < end && *p != '"') {
            if (*p == '\\') {
                p++;
                switch (*p) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case 'u': p += 4; s += '?'; break;
                default: s += *p; break;
                }
                p++;
            } else {
                s += *p++;
            }
        }
        p++;
        return s;
    }
    // Skips a value without building it
    void Skip() {
        Ws();
        if (*p == '"') {
            String();
        } else if (*p == '[' || *p == '{') {
            const char open = *p, close = open == '[' ? ']' : '}';
            int depth = 0;
            do {
                if (*p == '"') {
                    String();
                    continue;
                }
                if (*p == open) {
                    depth++;
                } else if (*p == close) {
                    depth--;
                }
                p++;
            } while (depth > 0 && p < end);
        } else {
            while (p < end && *p != ',' && *p != ']' && *p != '}') {
                p++;
            }
        }
    }
    Json Value(const char *skipKey = nullptr) {
        Json j;
        Ws();
        if (*p == '{') {
            j.type = Json::Obj;
            p++;
            Ws();
            while (*p != '}') {
                Ws();
                const std::string key = String();
                Ws();
                p++; // colon
                if (skipKey && key == skipKey) {
                    Skip();
                } else {
                    j.obj[key] = Value(skipKey);
                }
                Ws();
                if (*p == ',') {
                    p++;
                }
                Ws();
            }
            p++;
        } else if (*p == '[') {
            j.type = Json::Arr;
            p++;
            Ws();
            while (*p != ']') {
                j.arr.push_back(Value(skipKey));
                Ws();
                if (*p == ',') {
                    p++;
                }
                Ws();
            }
            p++;
        } else if (*p == '"') {
            j.type = Json::Str;
            j.str = String();
        } else {
            char *e;
            j.num = strtod(p, &e);
            if (e == p) { // true, false, null
                while (p < end && *p != ',' && *p != ']' && *p != '}') {
                    p++;
                }
            } else {
                p = e;
            }
            j.type = Json::Num;
        }
        return j;
    }
};

bool ReadFile(const std::string &path, bool gz, std::string &out) {
    std::string cmd = gz ? "gzip -dc '" + path + "'" : "cat '" + path + "'";
    FILE *f = popen(cmd.c_str(), "r");
    if (!f) {
        return false;
    }
    char buf[1 << 16];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    return pclose(f) == 0;
}

} // namespace
