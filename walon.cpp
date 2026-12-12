// walon — English / French / Walloon (rifondou or Feller) dictionary tool.
//
//
// Build (Linux/macOS):  g++ -std=c++17 -O2 -o walon walon.cpp
// Build (Windows/MSVC): cl /std:c++17 /O2 /EHsc /utf-8 walon.cpp
// Build (MinGW):        x86_64-w64-mingw32-g++ -std=c++17 -O2 -static -o walon.exe walon.cpp
//
// The dictionary is compiled in from walon_data.inc. Use --data FILE to load a
// different TSV with the same columns instead.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <tuple>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#ifndef WALON_NO_EMBED
#include "walon_data.inc"   // defines: static const unsigned char kWalonData[]; static const size_t kWalonDataLen;
#endif

static const char* kVersion = "1.0";

// ───────────────────────── UTF-8 helpers ─────────────────────────

static std::u32string toU32(const std::string& s) {
    std::u32string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        char32_t cp;
        int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
        else if ((c >> 3) == 30) { cp = c & 0x07; n = 4; }
        else { ++i; continue; }
        if (i + n > s.size()) break;
        for (int k = 1; k < n; ++k) cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
        out.push_back(cp);
        i += n;
    }
    return out;
}

static std::string toU8(const std::u32string& s) {
    std::string out;
    for (char32_t cp : s) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    }
    return out;
}

static char32_t lowerCp(char32_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if ((c >= 0xC0 && c <= 0xDE) && c != 0xD7) return c + 32;   // Latin-1 capitals
    if (c == 0x152) return 0x153;                               // Œ
    return c;
}

// Base letter without accent (for accent-insensitive matching).
static char32_t baseCp(char32_t c) {
    switch (c) {
        case U'à': case U'á': case U'â': case U'ã': case U'ä': case U'å': return 'a';
        case U'è': case U'é': case U'ê': case U'ë': return 'e';
        case U'ì': case U'í': case U'î': case U'ï': return 'i';
        case U'ò': case U'ó': case U'ô': case U'õ': case U'ö': return 'o';
        case U'ù': case U'ú': case U'û': case U'ü': return 'u';
        case U'ÿ': return 'y';
        case U'ç': return 'c';
        case U'ñ': return 'n';
        case U'’': case U'‘': case U'`': return '\'';
        default: return c;
    }
}

static std::u32string lowerU(const std::u32string& s) {
    std::u32string o(s);
    for (auto& c : o) { c = lowerCp(c); if (c == U'’' || c == U'‘') c = '\''; }
    return o;
}

static std::string lower(const std::string& s) { return toU8(lowerU(toU32(s))); }

// lowercase + strip accents + squeeze spaces
static std::string fold(const std::string& s) {
    std::u32string u = lowerU(toU32(s)), o;
    for (char32_t c : u) {
        if (c == U'œ') { o += U"oe"; continue; }
        if (c == U'æ') { o += U"ae"; continue; }
        o.push_back(baseCp(c));
    }
    std::string r = toU8(o), out;
    bool sp = false;
    for (char ch : r) {
        if (ch == ' ' || ch == '\t') { if (!out.empty()) sp = true; continue; }
        if (sp) { out += ' '; sp = false; }
        out += ch;
    }
    return out;
}

static void replaceAll(std::u32string& s, const std::u32string& a, const std::u32string& b) {
    if (a.empty()) return;
    size_t p = 0;
    while ((p = s.find(a, p)) != std::u32string::npos) { s.replace(p, a.size(), b); p += b.size(); }
}

static std::vector<std::string> split(const std::string& s, const std::string& sep) {
    std::vector<std::string> out;
    size_t a = 0, b;
    while ((b = s.find(sep, a)) != std::string::npos) { out.push_back(s.substr(a, b - a)); a = b + sep.size(); }
    out.push_back(s.substr(a));
    return out;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static size_t levenshtein(const std::u32string& a, const std::u32string& b) {
    std::vector<size_t> prev(b.size() + 1), cur(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) prev[j] = j;
    for (size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (size_t j = 1; j <= b.size(); ++j)
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

// ───────────────────────── Rifondou → Feller ─────────────────────────
// Diasystemic graphemes of rifondou walon and their usual Feller spellings
// per region (after the Walloon orthography tables: Liège, Namur, Charleroi,
// and the south/Bastogne area). Each rule may give several alternatives.

enum Dialect { D_LIEGE, D_NAMUR, D_CHARLEROI, D_SOUTH, D_COUNT };
static const char* kDialectName[D_COUNT] = {"liege", "namur", "charleroi", "south"};
static const char* kDialectLabel[D_COUNT] = {"Liège (east)", "Namur (centre)", "Charleroi (west)", "Bastogne (south)"};

struct Rule { const char* rif; const char* alt[D_COUNT]; };   // alternatives separated by '|'
// Order matters: longer graphemes first.
static const Rule kRules[] = {
    {"exh", {"èh", "èch", "èch", "èch"}},
    {"esch", {"èh", "èch", "èsk", "èch"}},
    {"sch", {"h", "ch", "sk|esk", "ch"}},
    {"xh",  {"h", "ch", "ch", "ch"}},
    {"jh",  {"h", "j", "j", "j"}},
    {"sh",  {"s", "ch", "ch", "ch"}},
    {"aedje", {"èdje", "adje", "âdje", "èdje"}},
    {"ae",  {"è", "a", "a", "è"}},
    {"ea",  {"ê", "ia", "ia", "ê|é"}},
    {"oe",  {"eû", "wè", "wè", "wa"}},
    {"oi",  {"ô|oû", "wa", "è|é", "a"}},
    {"ai",  {"ê", "ê", "é", "ê"}},
    {"én",  {"in", "in", "in|é", "in"}},
    {"å",   {"å|â|ô", "ô|â", "â|ô", "â|ô"}},
};

static std::vector<std::u32string> fellerForms(const std::string& rif, int d, size_t cap = 8) {
    std::u32string src = lowerU(toU32(rif));
    std::vector<std::u32string> forms{U""};
    size_t i = 0;
    while (i < src.size()) {
        bool hit = false;
        for (const Rule& r : kRules) {
            std::u32string g = toU32(r.rif);
            if (src.compare(i, g.size(), g) == 0) {
                // "ea" inside "-eant"/"-ean" stays (rare); only treat word-final or before consonant/space
                std::vector<std::string> alts = split(r.alt[d], "|");
                std::vector<std::u32string> next;
                for (auto& f : forms)
                    for (auto& a : alts) {
                        if (next.size() >= cap) break;
                        next.push_back(f + toU32(a));
                    }
                forms.swap(next);
                i += g.size();
                hit = true;
                break;
            }
        }
        if (!hit) { for (auto& f : forms) f.push_back(src[i]); ++i; }
    }
    return forms;
}

// Spelling skeleton: collapses the regional differences above so that a Feller
// spelling from any region and its rifondou form give (nearly) the same key.
static std::u32string skeleton(const std::string& s) {
    std::u32string u = lowerU(toU32(s));
    // multigraphs first
    const std::pair<const char32_t*, const char32_t*> M[] = {
        {U"tch", U"T"}, {U"dj", U"D"}, {U"sch", U"H"}, {U"xh", U"H"}, {U"jh", U"H"}, {U"sh", U"H"},
        {U"ch", U"H"}, {U"hy", U"H"}, {U"sk", U"H"},
        {U"aedje", U"AD"}, {U"èdje", U"AD"}, {U"adje", U"AD"}, {U"âdje", U"AD"},
        {U"oe", U"W"}, {U"oi", U"W"}, {U"eû", U"W"}, {U"wè", U"W"}, {U"wê", U"W"}, {U"wa", U"W"}, {U"wâ", U"W"},
        {U"ea", U"E"}, {U"ia", U"E"}, {U"ae", U"A"}, {U"ai", U"E"}, {U"aî", U"E"},
        {U"én", U"N"}, {U"in", U"N"}, {U"în", U"N"},
        {U"oû", U"U"}, {U"ou", U"U"},
    };
    for (auto& m : M) replaceAll(u, m.first, m.second);
    std::u32string o;
    for (char32_t c : u) {
        switch (c) {
            case U'h': case U'j': o += U'H'; break;
            case U'å': case U'â': case U'ô': case U'o': case U'ò': o += U'O'; break;
            case U'à': case U'a': o += U'A'; break;
            case U'è': case U'ê': case U'é': case U'e': case U'ë': o += U'E'; break;
            case U'î': case U'i': case U'ì': o += U'I'; break;
            case U'û': case U'u': case U'ù': o += U'Y'; break;
            case '\'': case U'’': case ' ': case '-': break;
            default: o += c;
        }
    }
    // collapse doubled letters
    std::u32string r;
    for (char32_t c : o) if (r.empty() || r.back() != c) r.push_back(c);
    return r;
}

// ───────────────────────── Dictionary ─────────────────────────

struct Row {
    std::string en, wa, fr, pos, ctx, page, src;
    bool flag = false;
    std::vector<std::string> enTerms, enTermsTo;   // folded, "to " stripped / kept
    std::string fen, ffr, fwa;                     // folded fields
    std::u32string skel;
    std::vector<std::string> feller[D_COUNT];     // folded generated Feller forms
};

static std::vector<Row> gRows;

static std::vector<std::string> enTerms(const std::string& en, bool keepTo) {
    std::vector<std::string> out;
    for (auto t : split(en, "; ")) {
        // drop parenthetical notes
        std::string o;
        int depth = 0;
        for (char c : t) { if (c == '(') depth++; else if (c == ')') { if (depth) depth--; } else if (!depth) o += c; }
        o = fold(trim(o));
        if (!keepTo && o.rfind("to ", 0) == 0) o = o.substr(3);
        if (!o.empty()) out.push_back(o);
    }
    return out;
}

static void parseData(std::istream& in) {
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) { first = false; if (line.rfind("english\t", 0) == 0) continue; }
        auto f = split(line, "\t");
        if (f.size() < 8) continue;
        Row r;
        r.en = f[0]; r.wa = f[1]; r.fr = f[2]; r.pos = f[3]; r.ctx = f[4]; r.page = f[5]; r.src = f[6];
        r.flag = f[7] == "yes";
        if (r.wa.empty()) continue;
        r.enTerms = enTerms(r.en, false);
        r.enTermsTo = enTerms(r.en, true);
        r.fen = fold(r.en); r.ffr = fold(r.fr); r.fwa = fold(r.wa);
        r.skel = skeleton(r.wa);
        gRows.push_back(std::move(r));
    }
}

static void buildFeller() {
    for (auto& r : gRows)
        for (int d = 0; d < D_COUNT; ++d)
            for (auto& f : fellerForms(r.wa, d)) r.feller[d].push_back(lower(toU8(f)));
}

// ───────────────────────── Options ─────────────────────────

enum Lang { L_EN, L_FR, L_WA, L_FELLER, L_NONE };

struct Opts {
    Lang from = L_EN, to = L_WA;
    int dialect = -1;            // -1 = any
    bool all = false;            // show every match, not just the best tier
    bool unchecked = false;      // include rows flagged for review
    bool verbose = false;        // show French/English, context, page
    bool tsv = false, json = false;
    bool gloss = false;          // sentence translation (grammar-aware for en<->wa)
    bool conj = false;           // print conjugation tables
    bool analyze = false;        // analyse Walloon verb forms
    bool fuzzy = true;
    int maxDist = -1;            // edit distance for fuzzy (auto when -1)
    int limit = 12;
    std::string dataFile, grammarFile;
    std::vector<std::string> words;
};

static Lang parseLang(std::string s) {
    s = lower(s);
    if (s == "en" || s == "english" || s == "eng") return L_EN;
    if (s == "fr" || s == "french" || s == "fra" || s == "francais" || s == "français") return L_FR;
    if (s == "wa" || s == "rif" || s == "rifondou" || s == "walloon" || s == "walon" || s == "wln") return L_WA;
    if (s == "feller" || s == "fel" || s == "dialect") return L_FELLER;
    return L_NONE;
}
static const char* langName(Lang l) {
    switch (l) { case L_EN: return "English"; case L_FR: return "French"; case L_WA: return "rifondou"; case L_FELLER: return "Feller"; default: return "?"; }
}

static int parseDialect(std::string s) {
    s = fold(s);
    if (s == "any" || s == "all") return -1;
    if (s == "liege" || s == "lg" || s == "east" || s == "liegeois") return D_LIEGE;
    if (s == "namur" || s == "na" || s == "centre" || s == "center" || s == "namurois") return D_NAMUR;
    if (s == "charleroi" || s == "ch" || s == "west" || s == "carolo") return D_CHARLEROI;
    if (s == "south" || s == "bastogne" || s == "sud" || s == "ba") return D_SOUTH;
    return -2;
}

// ───────────────────────── Matching ─────────────────────────

struct Hit { const Row* r; int score; std::string via; };   // via: the matched form (for Feller input)

static bool wordIn(const std::string& hay, const std::string& needle) {
    size_t p = 0;
    auto isW = [](unsigned char c) { return std::isalnum(c) || c >= 0x80; };
    while ((p = hay.find(needle, p)) != std::string::npos) {
        bool a = p == 0 || !isW((unsigned char)hay[p - 1]);
        size_t e = p + needle.size();
        bool b = e >= hay.size() || !isW((unsigned char)hay[e]);
        if (a && b) return true;
        ++p;
    }
    return false;
}

static std::vector<Hit> lookupOnce(const std::string& query, const Opts& o);

// English inflections: eats -> eat, houses -> house, walked -> walk, singing -> sing, cities -> city
static std::vector<std::string> enLemmas(const std::string& w) {
    std::vector<std::string> v;
    auto ends = [&](const char* suf) { size_t n = std::strlen(suf); return w.size() > n + 1 && w.compare(w.size() - n, n, suf) == 0; };
    if (ends("ies")) v.push_back(w.substr(0, w.size() - 3) + "y");
    if (ends("es")) v.push_back(w.substr(0, w.size() - 2));
    if (ends("s") && !ends("ss")) v.push_back(w.substr(0, w.size() - 1));
    if (ends("ied")) v.push_back(w.substr(0, w.size() - 3) + "y");
    if (ends("ed")) { v.push_back(w.substr(0, w.size() - 2)); v.push_back(w.substr(0, w.size() - 1)); }
    if (ends("ing")) { v.push_back(w.substr(0, w.size() - 3)); v.push_back(w.substr(0, w.size() - 3) + "e"); }
    return v;
}

static std::vector<Hit> lookup(const std::string& query, const Opts& o) {
    auto hits = lookupOnce(query, o);
    if (o.from == L_EN && (hits.empty() || hits.front().score < 90) && query.find(' ') == std::string::npos) {
        for (auto& l : enLemmas(fold(trim(query)))) {
            auto h2 = lookupOnce(l, o);
            if (!h2.empty() && h2.front().score >= 90) return h2;
        }
    }
    return hits;
}

static std::vector<Hit> lookupOnce(const std::string& query, const Opts& o) {
    std::vector<Hit> hits;
    std::string q = fold(trim(query));
    if (q.empty()) return hits;
    std::string qNoTo = q.rfind("to ", 0) == 0 ? q.substr(3) : q;
    std::string ql = lower(trim(query));
    std::u32string qs = skeleton(query);

    for (const Row& r : gRows) {
        if (r.flag && !o.unchecked) continue;
        int s = 0;
        std::string via;
        switch (o.from) {
            case L_EN:
                if (std::find(r.enTermsTo.begin(), r.enTermsTo.end(), q) != r.enTermsTo.end()) s = 100;
                else if (std::find(r.enTerms.begin(), r.enTerms.end(), qNoTo) != r.enTerms.end()) s = 90;
                else if (wordIn(r.fen, q)) s = 50;
                break;
            case L_FR:
                if (r.ffr == q) s = 100;
                else if (wordIn(r.ffr, q)) s = 50;
                break;
            case L_WA:
                if (lower(r.wa) == ql) s = 100;
                else if (r.fwa == q) s = 95;
                else if (r.skel == qs) s = 80;
                else if (wordIn(r.fwa, q)) s = 50;
                break;
            case L_FELLER: {
                int d0 = o.dialect < 0 ? 0 : o.dialect, d1 = o.dialect < 0 ? D_COUNT - 1 : o.dialect;
                for (int d = d0; d <= d1 && s < 100; ++d)
                    for (auto& f : r.feller[d]) {
                        if (f == ql) { s = 100; via = f; break; }
                        if (s < 92 && fold(f) == q) { s = 92; via = f; }
                    }
                if (!s && lower(r.wa) == ql) s = 90;          // already rifondou
                if (!s && r.skel == qs) s = 80;
                if (!s && wordIn(r.fwa, q)) s = 40;
                break;
            }
            default: break;
        }
        if (s) hits.push_back({&r, s, via});
    }

    // fuzzy fallback for Walloon input (also when only phrase-substring matches were found)
    int topScore = 0;
    for (auto& h : hits) topScore = std::max(topScore, h.score);
    if (topScore < 80 && o.fuzzy && (o.from == L_WA || o.from == L_FELLER) && qs.size() >= 3) {
        size_t maxd = o.maxDist >= 0 ? (size_t)o.maxDist : (qs.size() <= 4 ? 1 : 2);
        size_t best = maxd + 1;
        std::vector<Hit> fz;
        for (const Row& r : gRows) {
            if (r.flag && !o.unchecked) continue;
            if (r.skel.size() + maxd < qs.size() || qs.size() + maxd < r.skel.size()) continue;
            size_t d = levenshtein(qs, r.skel);
            if (d > maxd) continue;
            if (d < best) { best = d; fz.clear(); }
            if (d == best) {
                // tie-break on the plain (accent-folded) spelling distance
                size_t raw = levenshtein(toU32(q), toU32(r.fwa));
                fz.push_back({&r, (int)(30 - d * 10 - std::min<size_t>(9, raw)), "~"});
            }
        }
        if (!fz.empty()) {
            for (auto& h : fz) h.score += 30;   // fuzzy (≈51-60) beats phrase-substring (40-50)
            hits = fz;
        }
    }
    auto rank = [](const Hit& h) {
        // prefer: higher score, French->Walloon half (cleaner), plain words over phrases, short glosses
        return std::make_tuple(-h.score, h.r->src == "fr-wa" ? 0 : 1, h.r->pos == "phrase" ? 1 : 0,
                               (int)h.r->en.size() / 12);
    };
    std::stable_sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) { return rank(a) < rank(b); });
    if (!o.all && !hits.empty()) {
        int top = hits.front().score;
        int floor = top >= 90 ? 90 : top;   // keep the best tier (exact forms together)
        hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const Hit& h) { return h.score < floor; }), hits.end());
    }
    return hits;
}

static std::vector<std::string> outputsFor(const Hit& h, const Opts& o) {
    const Row& r = *h.r;
    switch (o.to) {
        case L_EN: { std::vector<std::string> v; for (auto& t : split(r.en, "; ")) if (!t.empty()) v.push_back(t); return v; }
        case L_FR: return {r.fr};
        case L_WA: return {r.wa};
        case L_FELLER: {
            std::vector<std::string> v;
            int d0 = o.dialect < 0 ? 0 : o.dialect, d1 = o.dialect < 0 ? D_COUNT - 1 : o.dialect;
            for (int d = d0; d <= d1; ++d)
                for (auto& f : r.feller[d]) {
                    std::string s = o.dialect < 0 ? f + " (" + kDialectName[d] + ")" : f;
                    if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
                }
            return v;
        }
        default: return {};
    }
}

// ───────────────────────── Output ─────────────────────────

static std::string jsonEsc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o;
}

static void printResult(const std::string& word, const std::vector<Hit>& hits, const Opts& o, bool& firstJson) {
    // unique outputs in order
    std::vector<std::pair<std::string, const Hit*>> outs;
    std::set<std::string> seen;
    for (auto& h : hits)
        for (auto& s : outputsFor(h, o))
            if (seen.insert(s + "\x1f" + (o.verbose ? h.r->fr + h.r->ctx : "")).second) outs.push_back({s, &h});
    if ((int)outs.size() > o.limit && !o.all) outs.resize(o.limit);

    if (o.json) {
        std::cout << (firstJson ? "" : ",\n") << "  {\"input\":\"" << jsonEsc(word) << "\",\"results\":[";
        firstJson = false;
        for (size_t i = 0; i < outs.size(); ++i) {
            const Row& r = *outs[i].second->r;
            std::cout << (i ? "," : "") << "\n    {\"output\":\"" << jsonEsc(outs[i].first) << "\",\"rifondou\":\"" << jsonEsc(r.wa)
                      << "\",\"english\":\"" << jsonEsc(r.en) << "\",\"french\":\"" << jsonEsc(r.fr) << "\",\"pos\":\"" << jsonEsc(r.pos)
                      << "\",\"context\":\"" << jsonEsc(r.ctx) << "\",\"page\":" << (r.page.empty() ? "null" : r.page)
                      << ",\"fuzzy\":" << (outs[i].second->via == "~" ? "true" : "false") << ",\"checked\":" << (r.flag ? "false" : "true") << "}";
        }
        std::cout << (outs.empty() ? "]}" : "\n  ]}");
        return;
    }
    if (o.tsv) {
        if (outs.empty()) std::cout << word << "\t\t\t\t\t\n";
        for (auto& p : outs) {
            const Row& r = *p.second->r;
            std::cout << word << '\t' << p.first << '\t' << r.wa << '\t' << r.en << '\t' << r.fr << '\t' << r.page
                      << (p.second->via == "~" ? "\tfuzzy" : "\t") << '\n';
        }
        return;
    }
    if (outs.empty()) { std::cout << word << "  →  (no match)\n"; return; }
    bool fuzzy = outs.front().second->via == "~";
    if (!o.verbose) {
        std::cout << word << "  →  ";
        for (size_t i = 0; i < outs.size(); ++i) std::cout << (i ? ", " : "") << outs[i].first;
        if (fuzzy) std::cout << "   (closest spelling match)";
        std::cout << '\n';
        return;
    }
    std::cout << word << (fuzzy ? "   (closest spelling match)" : "") << '\n';
    for (auto& p : outs) {
        const Row& r = *p.second->r;
        std::cout << "  " << p.first;
        std::string info;
        if (o.to != L_WA) info += "rifondou: " + r.wa;
        if (o.to != L_EN) info += std::string(info.empty() ? "" : "; ") + "English: " + r.en;
        if (o.to != L_FR) info += std::string(info.empty() ? "" : "; ") + "French: " + r.fr;
        if (!r.ctx.empty()) info += "; context: " + r.ctx;
        if (!r.pos.empty()) info += "; " + r.pos;
        if (!r.page.empty()) info += "; p. " + r.page;
        if (r.flag) info += "; UNCHECKED";
        std::cout << "    [" << info << "]\n";
    }
}

#include "grammar.hpp"

// Word-by-word gloss of a sentence: tries 3-, 2- and 1-word chunks.
static void glossSentence(const std::string& line, const Opts& o) {
    std::vector<std::string> toks;
    {
        std::string cur;
        for (char c : line) {
            if (c == ' ' || c == ',' || c == '.' || c == '!' || c == '?' || c == ';' || c == ':' || c == '"') {
                if (!cur.empty()) { toks.push_back(cur); cur.clear(); }
            } else cur += c;
        }
        if (!cur.empty()) toks.push_back(cur);
    }
    Opts o2 = o; o2.all = false;
    std::string outLine;
    for (size_t i = 0; i < toks.size();) {
        bool done = false;
        for (size_t n = std::min<size_t>(3, toks.size() - i); n >= 1 && !done; --n) {
            std::string chunk;
            for (size_t k = 0; k < n; ++k) chunk += (k ? " " : "") + toks[i + k];
            o2.fuzzy = (n == 1) && o.fuzzy;
            auto hits = lookup(chunk, o2);
            if (!hits.empty() && (hits.front().score >= 90 || (n == 1 && hits.front().via == "~"))) {
                auto outs = outputsFor(hits.front(), o2);
                std::string best = outs.empty() ? chunk : outs.front();
                if (o.to == L_EN) best = split(best, "; ").front();
                outLine += (outLine.empty() ? "" : " ") + best;
                if (o.verbose) std::cout << "  " << chunk << "  →  " << best << (hits.front().via == "~" ? "  (closest)" : "") << '\n';
                i += n; done = true;
            }
            if (n == 1 && !done && !hits.empty()) {
                auto outs = outputsFor(hits.front(), o2);
                std::string best = outs.empty() ? chunk : outs.front();
                if (o.to == L_EN) best = split(best, "; ").front();
                outLine += (outLine.empty() ? "" : " ") + best + "?";
                if (o.verbose) std::cout << "  " << chunk << "  →  " << best << "  (partial match)\n";
                ++i; done = true;
            }
            if (n == 1 && !done) {
                outLine += (outLine.empty() ? "" : " ") + std::string("[") + chunk + "]";
                if (o.verbose) std::cout << "  " << chunk << "  →  ?\n";
                ++i; done = true;
            }
        }
    }
    std::cout << outLine << '\n';
}

// ───────────────────────── Main ─────────────────────────

static void usage() {
    std::cout <<
R"(walon )" << kVersion << R"( — English / French / Walloon dictionary tool

USAGE
  walon [options] WORD...          look up each word (or phrase in quotes)
  walon [options] < words.txt      one word or phrase per line
  walon [options] -i               interactive prompt

LANGUAGES (-f from, -t to)
  en        English
  fr        French
  wa        Walloon, rifondou (standard) spelling   [aliases: rif, rifondou, walloon]
  feller    Walloon, Feller (regional) spelling — needs or accepts -d

OPTIONS
  -f, --from LANG      input language            (default: en)
  -t, --to LANG        output language           (default: wa)
  -d, --dialect NAME   Feller region: liege, namur, charleroi, south, any (default: any)
  -v, --verbose        show the other languages, context, word type and page
  -a, --all            show every match, not just the best ones
  -n, --limit N        max results per word      (default: 12)
  -u, --unchecked      include rows flagged for review (scan errors possible)
  -g, --gloss          treat each input as a sentence: word-by-word gloss
      --no-fuzzy       no closest-spelling fallback for Walloon input
      --dist N         max spelling distance for the fallback (default: auto)
      --tsv            tab-separated output
      --json           JSON output
      --data FILE      use this lexicon TSV instead of the built-in one
      --dialects       list Feller regions and the spelling rules used
      --stats          show dictionary statistics
  -h, --help           this help
      --version        version and source

EXAMPLES
  walon house                          English → rifondou
  walon -f en -t feller -d liege house English → Liège Feller spelling
  walon -f feller -d liege mohon       Liège Feller → rifondou   (måjhon)
  walon -f feller -t en pèchon         any Feller → English
  walon -f wa -t feller -d namur tchapea   rifondou → Namur Feller (tchapia)
  walon -f fr -t wa -v maison          French → rifondou, with details
  walon -f wa -t en -g "dji vos voe voltî"   word-by-word gloss

NOTES
  Feller spellings are produced from rifondou by rule (xh, jh, sch, sh, å,
  ea, ae, oe, oi, ai, én) and are approximate: real Feller spellings vary by
  village and writer. Input in Feller is matched exactly first, then by a
  spelling skeleton, then by closest spelling.
  Data: Y. Bauthière, Motî d' potche (© Yoran Embanner 2009); English added.
)";
}

static void showDialects() {
    std::cout << "Feller regions and the rifondou → Feller rules used (alternatives separated by |)\n\n";
    std::printf("  %-8s", "rif.");
    for (int d = 0; d < D_COUNT; ++d) std::printf("%-18s", kDialectLabel[d]);
    std::cout << '\n';
    for (const Rule& r : kRules) {
        std::cout << "  " << r.rif;
        for (int pad = (int)toU32(r.rif).size(); pad < 8; ++pad) std::cout << ' ';
        for (int d = 0; d < D_COUNT; ++d) {
            std::string a = r.alt[d];
            std::cout << a;
            for (int pad = (int)toU32(a).size(); pad < 18; ++pad) std::cout << ' ';
        }
        std::cout << '\n';
    }
    std::cout << "\n  -d names: liege (lg, east), namur (na, centre), charleroi (ch, west), south (bastogne), any\n";
}

int main(int argc, char** argv) {
    std::vector<std::string> args;
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    {
        int wargc = 0;
        LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
        for (int i = 1; i < wargc; ++i) {
            int n = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
            std::string s(n > 0 ? n - 1 : 0, '\0');
            WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, &s[0], n, nullptr, nullptr);
            args.push_back(s);
        }
        LocalFree(wargv);
    }
#else
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
#endif
    (void)argc; (void)argv;

    Opts o;
    bool interactive = false, stats = false, dialects = false;
    auto need = [&](size_t& i) -> std::string {
        if (i + 1 >= args.size()) { std::cerr << "walon: " << args[i] << " needs a value\n"; std::exit(2); }
        return args[++i];
    };
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "-h" || a == "--help" || a == "/?") { usage(); return 0; }
        else if (a == "--version") { std::cout << "walon " << kVersion << "\nData: Yannick Bauthière, Motî d' potche walon-francès & francès-walon, © Yoran Embanner 2009. English glosses added.\n"; return 0; }
        else if (a == "-f" || a == "--from") { o.from = parseLang(need(i)); if (o.from == L_NONE) { std::cerr << "walon: unknown language '" << args[i] << "' (en, fr, wa, feller)\n"; return 2; } }
        else if (a == "-t" || a == "--to") { o.to = parseLang(need(i)); if (o.to == L_NONE) { std::cerr << "walon: unknown language '" << args[i] << "' (en, fr, wa, feller)\n"; return 2; } }
        else if (a == "-d" || a == "--dialect") { o.dialect = parseDialect(need(i)); if (o.dialect == -2) { std::cerr << "walon: unknown dialect '" << args[i] << "' (liege, namur, charleroi, south, any)\n"; return 2; } }
        else if (a == "-v" || a == "--verbose") o.verbose = true;
        else if (a == "-a" || a == "--all") o.all = true;
        else if (a == "-u" || a == "--unchecked") o.unchecked = true;
        else if (a == "-g" || a == "--gloss") o.gloss = true;
        else if (a == "-i" || a == "--interactive") interactive = true;
        else if (a == "-c" || a == "--conj") o.conj = true;
        else if (a == "--analyze" || a == "--analyse") o.analyze = true;
        else if (a == "-n" || a == "--limit") o.limit = std::max(1, std::atoi(need(i).c_str()));
        else if (a == "--no-fuzzy") o.fuzzy = false;
        else if (a == "--dist") o.maxDist = std::atoi(need(i).c_str());
        else if (a == "--tsv") o.tsv = true;
        else if (a == "--json") o.json = true;
        else if (a == "--data") o.dataFile = need(i);
        else if (a == "--grammar") o.grammarFile = need(i);
        else if (a == "--stats") stats = true;
        else if (a == "--dialects") dialects = true;
        else if (a.size() > 1 && a[0] == '-' && a != "-") { std::cerr << "walon: unknown option " << a << " (try --help)\n"; return 2; }
        else o.words.push_back(a);
    }
    if (dialects) { showDialects(); return 0; }

    if (!o.dataFile.empty()) {
        std::ifstream f(o.dataFile, std::ios::binary);
        if (!f) { std::cerr << "walon: cannot open " << o.dataFile << '\n'; return 1; }
        parseData(f);
    } else {
#ifndef WALON_NO_EMBED
        std::string s(reinterpret_cast<const char*>(kWalonData), kWalonDataLen);
        std::istringstream in(s);
        parseData(in);
#else
        std::cerr << "walon: built without data; use --data lexicon.tsv\n";
        return 1;
#endif
    }
    if (o.from == L_FELLER || o.to == L_FELLER) buildFeller();
#ifndef WALON_NO_EMBED
    {
        std::string gs(reinterpret_cast<const char*>(kGrammarData), kGrammarDataLen);
        std::istringstream gin(gs);
        loadGrammar(gin);
    }
#endif
    if (!o.grammarFile.empty()) {
        std::ifstream gf(o.grammarFile, std::ios::binary);
        if (!gf) { std::cerr << "walon: cannot open " << o.grammarFile << '\n'; return 1; }
        gIrr.clear(); gIrrForms.clear(); gFunc.clear(); gFuncAll.clear(); gEnFunc.clear(); gIdioms.clear();
        loadGrammar(gf);
    }

    if (stats) {
        size_t checked = 0; std::set<std::string> wa, en, fr;
        for (auto& r : gRows) { if (!r.flag) checked++; wa.insert(r.wa); en.insert(r.en); fr.insert(r.fr); }
        std::cout << "rows: " << gRows.size() << " (" << checked << " checked)\n"
                  << "distinct rifondou forms: " << wa.size() << "\ndistinct English glosses: " << en.size()
                  << "\ndistinct French forms: " << fr.size() << '\n';
        return 0;
    }
    if (!o.conj && !o.analyze && o.from == o.to && o.from != L_FELLER && o.from != L_WA) { std::cerr << "walon: input and output language are the same\n"; return 2; }

    bool firstJson = true;
    if (o.json) std::cout << "[\n";
    auto handle = [&](const std::string& w) {
        std::string t = trim(w);
        if (t.empty()) return;
        if (o.gloss && o.from == L_EN && (o.to == L_WA || o.to == L_FELLER)) {
            GenResult g = englishToWalloon(t);
            std::string outText = g.text;
            if (o.to == L_FELLER) {   // convert word by word to the chosen Feller region
                std::string conv;
                for (auto& tok : split(g.text, " ")) {
                    auto ff = fellerForms(tok, o.dialect < 0 ? D_LIEGE : o.dialect);
                    conv += (conv.empty() ? "" : " ") + lower(toU8(ff.front()));
                }
                outText = conv;
                if (!outText.empty()) outText[0] = (char)std::toupper((unsigned char)outText[0]);
            }
            std::cout << outText << '\n';
            if (o.verbose) for (auto& n : g.notes) std::cout << "  note: " << n << '\n';
        } else if (o.gloss && (o.from == L_WA || o.from == L_FELLER) && o.to == L_EN) {
            W2E r = walloonToEnglish(t, o);
            std::cout << r.text << '\n';
        } else if (o.gloss) glossSentence(t, o);
        else if (o.analyze) {
            auto an = analyseVerb(lower(t));
            static const char* tn[] = {"present", "imperfect", "future", "conditional", "past participle", "gerund", "infinitive", "past"};
            static const char* pn[] = {"dji", "ti", "i/ele", "nos", "vos", "i (pl.)"};
            if (an.empty()) std::cout << t << "  →  not recognised as a verb form\n";
            for (auto& a : an)
                std::cout << t << "  →  " << a.lemma << " (to " << enBaseOfVerb(a.lemma) << "), " << tn[a.tense]
                          << (a.person >= 0 ? std::string(", ") + pn[a.person] : "") << '\n';
        } else if (o.conj) printConjugation(lower(t));
        else if (o.from == L_EN && (o.to == L_WA || o.to == L_FELLER) && !o.json && !o.tsv && t.find(' ') == std::string::npos &&
                 [&] { int tt = T_PRES; std::string b = enLemma(lower(t), tt); return !b.empty() && (tt == T_PAST || tt == T_PP); }()) {
            // English past tense / participle: show the Walloon perfect (died -> a morou)
            int tt = T_PRES;
            std::string base = enLemma(lower(t), tt);
            std::string inf = waVerbFor(base);
            Verb v = conjugate(inf);
            std::string pp = v.pp.empty() ? inf : v.pp;
            std::cout << t << "  →  dj' a " << pp << " (I " << t << ") · il a " << pp << " (he " << t << ")"
                      << "    [verb " << inf << " = to " << base << ", past participle " << pp << "]\n";
            if (o.verbose) printResult("to " + base, lookup("to " + base, o), o, firstJson);
        }
        else printResult(t, lookup(t, o), o, firstJson);
    };

    if (interactive) {
        std::cerr << "walon: " << langName(o.from) << " → " << langName(o.to)
                  << (o.dialect >= 0 ? std::string(" (") + kDialectName[o.dialect] + ")" : "")
                  << ". Type a word, or :q to quit.\n";
        std::string line;
        while (std::cerr << "> " << std::flush, std::getline(std::cin, line)) {
            if (trim(line) == ":q" || trim(line) == ":quit") break;
            handle(line);
        }
    } else if (!o.words.empty()) {
        if (o.gloss) {   // all words form one sentence
            std::string s;
            for (auto& w : o.words) s += (s.empty() ? "" : " ") + w;
            handle(s);
        } else for (auto& w : o.words) handle(w);
    } else {
        std::string line;
        while (std::getline(std::cin, line)) handle(line);
    }
    if (o.json) std::cout << "\n]\n";
    return 0;
}
