// RAWG game database: URLs, key checks, response parsing and error texts.
// See rawg_core.h. No console APIs (tests/rawg_tests.cpp builds this on CI).
#include "rawg_core.h"
#include "json_mini.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

namespace as5 {
namespace rawg {

static const char* API = "https://api.rawg.io/api";
static const char* MEDIA = "https://media.rawg.io/media/";
static const int PLATFORM_PS4 = 18;   // RAWG's platform id for PlayStation 4

bool validKey(const std::string& key, std::string& error) {
    if (key.empty()) { error = "Enter your RAWG API key."; return false; }
    for (char c : key) {
        unsigned char u = (unsigned char)c;
        if (u > 127 || !isalnum(u)) {
            error = "A RAWG API key has only letters and digits. Check for spaces or other characters.";
            return false;
        }
    }
    if (key.size() < 20 || key.size() > 64) {
        error = "A RAWG API key is 20 to 64 letters and digits long (RAWG keys are usually 32).";
        return false;
    }
    return true;
}

std::string urlEncode(const std::string& s) {
    static const char* HEX = "0123456789ABCDEF";
    std::string o;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        if ((u < 128 && isalnum(u)) || c == '-' || c == '_' || c == '.' || c == '~') o += c;
        else { o += '%'; o += HEX[u >> 4]; o += HEX[u & 15]; }
    }
    return o;
}

std::string testUrl(const std::string& key) {
    return std::string(API) + "/games?page_size=1&key=" + urlEncode(key);
}

std::string searchUrl(const std::string& query, const std::string& key) {
    return std::string(API) + "/games?search=" + urlEncode(query) + "&search_precise=true&platforms=" +
           std::to_string(PLATFORM_PS4) + "&page_size=12&key=" + urlEncode(key);
}

std::string detailsUrl(long long id, const std::string& key) {
    return std::string(API) + "/games/" + std::to_string(id) + "?key=" + urlEncode(key);
}

static std::string clip(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    size_t k = n;
    while (k > 0 && (((unsigned char)s[k]) & 0xC0) == 0x80) k--;   // keep UTF-8 whole
    return s.substr(0, k);
}

static std::string oneLine(const std::string& s, size_t n) {
    std::string o;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        if (c == '\n' || c == '\t') o += ' ';
        else if (u >= 32 && u != 127) o += c;
    }
    return clip(o, n);
}

static std::string names(const json::Value* arr) {
    std::string o;
    if (!arr || arr->type != json::Value::ARR) return o;
    int n = 0;
    for (const auto& v : arr->arr) {
        if (v.type != json::Value::OBJ) continue;
        std::string nm = oneLine(v.str("name"), 60);
        if (nm.empty()) continue;
        if (!o.empty()) o += ", ";
        o += nm;
        if (++n >= 6) break;
    }
    return o;
}

static std::string apiMessage(const json::Value& root) {
    if (root.type != json::Value::OBJ) return std::string();
    std::string m = root.str("error");
    if (m.empty()) m = root.str("detail");
    return oneLine(m, 160);
}

static long long idOf(const json::Value& v) {
    double d = v.num("id", 0.0);
    if (d < 1.0 || d > 9.0e15) return 0;
    return (long long)d;
}

static std::string imageOf(const json::Value& v, const char* key) {
    std::string u = v.str(key);
    return imageUrlAllowed(u) ? u : std::string();
}

bool parseSearch(const std::string& body, std::vector<SearchHit>& out, std::string& error) {
    out.clear();
    json::Value root;
    std::string perr;
    if (!json::parse(body, root, perr)) { error = "RAWG sent an answer AS5 could not read."; return false; }
    const json::Value* res = root.get("results");
    if (!res || res->type != json::Value::ARR) {
        std::string m = apiMessage(root);
        error = m.empty() ? std::string("RAWG sent an unexpected answer.") : "RAWG: " + m;
        return false;
    }
    for (const auto& v : res->arr) {
        if (v.type != json::Value::OBJ) continue;
        SearchHit h;
        h.id = idOf(v);
        h.name = oneLine(v.str("name"), 128);
        if (!h.id || h.name.empty()) continue;
        h.released = oneLine(v.str("released"), 10);
        h.image = imageOf(v, "background_image");
        out.push_back(h);
        if (out.size() >= 40) break;
    }
    return true;
}

bool parseDetails(const std::string& body, Details& out, std::string& error) {
    out = Details();
    json::Value root;
    std::string perr;
    if (!json::parse(body, root, perr)) { error = "RAWG sent an answer AS5 could not read."; return false; }
    if (root.type != json::Value::OBJ) { error = "RAWG sent an unexpected answer."; return false; }
    out.id = idOf(root);
    out.name = oneLine(root.str("name"), 128);
    if (!out.id || out.name.empty()) {
        std::string m = apiMessage(root);
        error = m.empty() ? std::string("RAWG did not return this game.") : "RAWG: " + m;
        return false;
    }
    std::string d = root.str("description_raw");
    if (d.empty()) d = stripHtml(root.str("description"));
    out.description = clip(d, 4000);
    out.released = oneLine(root.str("released"), 10);
    out.image = imageOf(root, "background_image");
    out.imageAdditional = imageOf(root, "background_image_additional");
    out.genres = names(root.get("genres"));
    out.developers = names(root.get("developers"));
    out.publishers = names(root.get("publishers"));
    return true;
}

std::string httpError(int code, const std::string& transportError) {
    char b[200];
    if (code == 401 || code == 403) {
        snprintf(b, sizeof(b), "RAWG did not accept the API key (HTTP %d). Check the key in Settings > Network.", code);
        return b;
    }
    if (code == 404) return "RAWG does not have this game (HTTP 404).";
    if (code == 429) return "RAWG's request limit for this key was reached (HTTP 429). Try again later.";
    if (code >= 500 && code < 600) {
        snprintf(b, sizeof(b), "RAWG is having problems right now (HTTP %d). Try again later.", code);
        return b;
    }
    if (code > 0) {
        snprintf(b, sizeof(b), "RAWG answered with HTTP %d.", code);
        return b;
    }
    std::string t = oneLine(transportError, 200);
    return "Couldn't reach RAWG" + (t.empty() ? std::string(". Check the console's internet connection.") : ": " + t);
}

std::string stripHtml(const std::string& html) {
    std::string o;
    bool tag = false;
    std::string tagName;
    for (size_t i = 0; i < html.size(); i++) {
        char c = html[i];
        if (tag) {
            if (c == '>') {
                tag = false;
                std::string t;
                for (char k : tagName) t += (char)tolower((unsigned char)k);
                if (t == "br" || t == "br/" || t == "p" || t == "/p") o += '\n';
                else o += ' ';
            } else if (tagName.size() < 8 && c != ' ') tagName += c;
            else if (c == ' ') tagName += '\x01';   // stop collecting the name
            continue;
        }
        if (c == '<') { tag = true; tagName.clear(); continue; }
        if (c == '&') {
            static const struct { const char* e; char c; } ENT[] = {
                { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&#39;", '\'' }, { "&nbsp;", ' ' } };
            bool done = false;
            for (const auto& e : ENT) {
                size_t n = strlen(e.e);
                if (html.compare(i, n, e.e) == 0) { o += e.c; i += n - 1; done = true; break; }
            }
            if (done) continue;
        }
        o += c;
    }
    // collapse runs of spaces and blank lines
    std::string r;
    for (char c : o) {
        if (c == ' ' && (r.empty() || r.back() == ' ' || r.back() == '\n')) continue;
        if (c == '\n') {
            while (!r.empty() && r.back() == ' ') r.pop_back();
            if (r.empty() || (r.size() >= 2 && r[r.size() - 1] == '\n' && r[r.size() - 2] == '\n')) continue;
        }
        r += c;
    }
    while (!r.empty() && (r.back() == ' ' || r.back() == '\n')) r.pop_back();
    return r;
}

bool imageUrlAllowed(const std::string& url) {
    size_t n = strlen(MEDIA);
    if (url.size() <= n || url.size() > 400 || url.compare(0, n, MEDIA) != 0) return false;
    for (char c : url) {
        unsigned char u = (unsigned char)c;
        if (u <= 32 || u >= 127 || c == '"' || c == '\\') return false;
    }
    return url.find("..") == std::string::npos;
}

std::string resizedImageUrl(const std::string& url, int width) {
    if (!imageUrlAllowed(url)) return std::string();
    size_t n = strlen(MEDIA);
    std::string rest = url.substr(n);
    if (rest.compare(0, 6, "games/") != 0 && rest.compare(0, 12, "screenshots/") != 0) return url;
    return std::string(MEDIA) + "resize/" + std::to_string(width) + "/-/" + rest;
}

std::string scrub(const std::string& text, const std::string& key) {
    if (key.empty()) return text;
    std::string o = text;
    size_t p = 0;
    while ((p = o.find(key, p)) != std::string::npos) { o.replace(p, key.size(), "[key hidden]"); p += 12; }
    std::string enc = urlEncode(key);
    if (enc != key) {
        p = 0;
        while ((p = o.find(enc, p)) != std::string::npos) { o.replace(p, enc.size(), "[key hidden]"); p += 12; }
    }
    return o;
}

std::string maskedKey(const std::string& key) {
    if (key.empty()) return "Not set";
    return "Saved (" + std::to_string(key.size()) + " characters, hidden)";
}

unsigned long long hash64(const std::string& s) {
    unsigned long long h = 1469598103934665603ull;
    for (char c : s) { h ^= (unsigned char)c; h *= 1099511628211ull; }
    return h;
}

} // namespace rawg
} // namespace as5
