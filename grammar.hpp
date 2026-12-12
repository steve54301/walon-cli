// grammar.hpp — Walloon (rifondou) morphology and simple sentence translation for walon.
// Included by walon.cpp after the dictionary code. Data: grammar.tsv (compiled in as kGrammarData).
//
// What it does
//   * conjugates verbs: irregular tables from grammar.tsv; regular classes -er, -î, -i, -e generated
//   * analyses Walloon verb forms back to the dictionary infinitive (+ tense, person)
//   * English -> Walloon for simple clauses: subject pronoun, auxiliaries (will, did, do, have, be -ing,
//     can, want, going to), negation, object pronouns, articles/possessives/demonstratives with
//     contraction (å, al, ås, do, del, des), adjectives before the noun, feminine agreement, prepositions,
//     yes/no and wh-questions, verb idioms (be hungry -> awè fwin)
//   * Walloon -> English: splits elisions (dj', t', l', n'...), recognises pronouns, clitics, negation
//     (n' ... nén), conjugated verbs, passé composé (awè + participle), aler + infinitive, idioms
//   Limits: one clause at a time works best; no relative clauses, subjunctive or word-order changes
//   beyond the above.

#pragma once

enum Tense { T_PRES = 0, T_IMPF = 1, T_FUT = 2, T_COND = 3, T_PP = 4, T_GER = 5, T_INF = 6, T_PAST = 7 };

struct Verb {
    std::string lemma, en, cls;
    std::vector<std::string> f[4];   // pres, impf, fut, cond (6 persons each)
    std::string pp, ger;
};

struct VForm { std::string lemma; int tense; int person; };   // person 0..5, -1 = any

static std::map<std::string, Verb> gIrr;                       // irregular verbs by lemma
static std::multimap<std::string, VForm> gIrrForms;            // form -> analyses
static std::map<std::string, std::pair<std::string, std::string>> gFunc;   // wa -> (en, role) (first wins)
static std::multimap<std::string, std::pair<std::string, std::string>> gFuncAll;
static std::map<std::string, std::string> gEnFunc;             // en -> wa
static std::vector<std::pair<std::string, std::string>> gIdioms;  // wa phrase (lemma + words) -> en
static std::map<std::string, std::string> gEnPast, gEnPP, gEnBaseOf;   // base->past, base->pp, past/pp->base
static std::set<std::string> gWaVerbs;                         // dictionary words glossed "to ..."
static std::map<std::string, std::string> gWaVerbEn;           // wa infinitive -> English base

#ifndef WALON_NO_EMBED
#include "grammar_data.inc"   // static const unsigned char kGrammarData[]; static const size_t kGrammarDataLen;
#endif

static std::vector<std::string> csv6(const std::string& s) {
    auto v = split(s, ",");
    for (auto& x : v) x = trim(x);
    return v;
}

static void loadGrammar(std::istream& in) {
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto f = split(line, "\t");
        if (f[0] == "VERB" && f.size() >= 10) {
            Verb v;
            v.lemma = f[1]; v.en = f[2]; v.cls = f[3];
            for (int t = 0; t < 4; ++t) v.f[t] = csv6(f[4 + t]);
            v.pp = f[8]; v.ger = f[9];
            for (int t = 0; t < 4; ++t)
                for (int p = 0; p < (int)v.f[t].size(); ++p) {
                    auto alts = split(v.f[t][p], "|");
                    for (auto& a : alts) gIrrForms.insert({a, {v.lemma, t, p}});
                    v.f[t][p] = alts[0];       // the first spelling is used when generating
                }
            for (auto& ppf : split(v.pp, "|")) gIrrForms.insert({ppf, {v.lemma, T_PP, -1}});
            v.pp = split(v.pp, "|")[0];
            gIrrForms.insert({v.ger, {v.lemma, T_GER, -1}});
            gIrrForms.insert({v.lemma, {v.lemma, T_INF, -1}});
            gIrr[v.lemma] = v;
        } else if (f[0] == "FUNC" && f.size() >= 4) {
            gFunc.insert({f[1], {f[2], f[3]}});
            gFuncAll.insert({f[1], {f[2], f[3]}});
        } else if (f[0] == "ENFUNC" && f.size() >= 3) {
            gEnFunc[f[1]] = f[2];
        } else if (f[0] == "IDIOM" && f.size() >= 3) {
            gIdioms.push_back({f[1], f[2]});
        } else if (f[0] == "ENIRR" && f.size() >= 4) {
            if (!gEnPast.count(f[3])) gEnPast[f[3]] = f[1];
            if (!gEnPP.count(f[3])) gEnPP[f[3]] = f[2];
            gEnBaseOf[f[1]] = f[3];
            gEnBaseOf[f[2]] = f[3];
        }
    }
    // verbs known to the dictionary
    for (auto& r : gRows) {
        if (r.flag) continue;
        for (auto& t : split(r.en, "; ")) {
            if (t.rfind("to ", 0) != 0) continue;
            std::string base = t.substr(3);
            static const std::set<std::string> notVerb = {"which", "whom", "the", "me", "him", "her", "us", "them", "you", "a", "an", "this", "that", "my", "your", "his", "our", "their", "it", "and", "or", "at"};
            if (r.pos != "v" && notVerb.count(split(base, " ")[0])) break;
            size_t par = base.find(" (");
            if (par != std::string::npos) base = base.substr(0, par);
            if (r.wa.find(' ') == std::string::npos && r.wa.find('\'') == std::string::npos && toU32(r.wa).size() >= 3) {
                gWaVerbs.insert(lower(r.wa));
                if (!gWaVerbEn.count(lower(r.wa))) gWaVerbEn[lower(r.wa)] = base;
            }
            break;
        }
    }
    for (auto& kv : gIrr) gWaVerbs.insert(kv.first);
}

// ───────────── helpers ─────────────

static bool endsWith(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

static bool startsVowel(const std::string& w) {
    if (w.empty()) return false;
    std::string f = fold(toU8(std::u32string(1, toU32(w)[0])));
    return !f.empty() && std::strchr("aeiouy", f[0]) != nullptr;
}

static bool isVowelCp(char32_t c) {
    char32_t b = baseCp(lowerCp(c));
    return b == 'a' || b == 'e' || b == 'i' || b == 'o' || b == 'u' || b == 'y';
}

// ───────────── conjugation ─────────────

static std::string verbClass(const std::string& inf) {
    if (gIrr.count(inf)) return "irr";
    if (endsWith(inf, "er")) return "er";
    if (endsWith(inf, "î")) return "î";
    if (endsWith(inf, "i")) return "i";
    if (endsWith(inf, "e")) return "e";
    return "";
}

static std::string futStem(const std::string& stem) {
    // tchant+rè; but a stem ending in consonant + r/l takes -erè (ovr-erè)
    std::u32string s = toU32(stem);
    if (s.size() >= 2 && (s.back() == 'r' || s.back() == 'l') && !isVowelCp(s[s.size() - 2])) return stem + "e";
    return stem;
}

static Verb conjugate(const std::string& inf) {
    auto it = gIrr.find(inf);
    if (it != gIrr.end()) return it->second;
    Verb v;
    v.lemma = inf;
    v.cls = verbClass(inf);
    v.en = gWaVerbEn.count(inf) ? gWaVerbEn[inf] : "";
    auto mk = [](const std::string& st, std::initializer_list<const char*> e) {
        std::vector<std::string> o;
        for (auto x : e) o.push_back(st + x);
        return o;
    };
    if (v.cls == "er") {
        std::string s = inf.substr(0, inf.size() - 2), fs = futStem(s);
        v.f[0] = mk(s, {"e", "es", "e", "ans", "ez", "èt"});
        v.f[1] = mk(s, {"éve", "éves", "éve", "éns", "îz", "ént"});
        v.f[2] = mk(fs, {"rè", "rès", "rè", "rans", "roz", "ront"});
        v.f[3] = mk(fs, {"reu", "reus", "reut", "réns", "rîz", "rént"});
        v.pp = s + "é"; v.ger = s + "ant";
    } else if (v.cls == "î") {
        std::string s = inf.substr(0, inf.size() - std::string("î").size()), fs = futStem(s);
        v.f[0] = mk(s, {"e", "es", "e", "ans", "îz", "èt"});
        v.f[1] = mk(s, {"éve", "éves", "éve", "éns", "îz", "ént"});   // approximate (Namur -éve; Liège -îve)
        v.f[2] = mk(fs, {"rè", "rès", "rè", "rans", "roz", "ront"});
        v.f[3] = mk(fs, {"reu", "reus", "reut", "réns", "rîz", "rént"});
        v.pp = s + "î"; v.ger = s + "ant";
    } else if (v.cls == "i") {
        std::string s = inf.substr(0, inf.size() - 1);
        v.f[0] = mk(s, {"i", "is", "it", "ixhans", "ixhoz", "ixhèt"});
        v.f[1] = mk(s, {"ixheu", "ixheus", "ixheut", "ixhéns", "ixhîz", "ixhént"});
        v.f[2] = mk(s, {"irè", "irès", "irè", "irans", "iroz", "iront"});
        v.f[3] = mk(s, {"ireu", "ireus", "ireut", "iréns", "irîz", "irént"});
        v.pp = s + "i"; v.ger = s + "ixhant";
    } else if (v.cls == "e") {
        std::string s = inf.substr(0, inf.size() - 1);          // vind-, met-, kinoxh-
        bool dStem = endsWith(s, "d");
        std::string sg = dStem ? s : inf;                         // dji vind / dji mete
        v.f[0] = {sg, sg + "s", sg, s + "ans", s + "oz", s + "èt"};
        v.f[1] = mk(s, {"eu", "eus", "eut", "éns", "îz", "ént"});
        v.f[2] = mk(s, {"rè", "rès", "rè", "rans", "roz", "ront"});
        v.f[3] = mk(s, {"reu", "reus", "reut", "réns", "rîz", "rént"});
        v.pp = s + "ou"; v.ger = s + "ant";
    }
    return v;
}

// analyse a (lowercase) Walloon word as a verb form
static std::vector<VForm> analyseVerb(const std::string& w) {
    std::vector<VForm> out;
    auto r = gIrrForms.equal_range(w);
    for (auto it = r.first; it != r.second; ++it) out.push_back(it->second);
    if (!out.empty()) return out;
    if (gWaVerbs.count(w)) { out.push_back({w, T_INF, -1}); return out; }
    // regular classes: try every ending, longest first
    struct E { const char* end; const char* inf; int tense; int person; };
    static const E ends[] = {
        // -er
        {"éves", "er", 1, 1}, {"éve", "er", 1, 0}, {"éns", "er", 1, 3}, {"ént", "er", 1, 5},
        {"rans", "er", 2, 3}, {"ront", "er", 2, 5}, {"rès", "er", 2, 1}, {"roz", "er", 2, 4}, {"rè", "er", 2, 0},
        {"reus", "er", 3, 1}, {"reut", "er", 3, 2}, {"réns", "er", 3, 3}, {"rîz", "er", 3, 4}, {"rént", "er", 3, 5}, {"reu", "er", 3, 0},
        {"ans", "er", 0, 3}, {"ez", "er", 0, 4}, {"èt", "er", 0, 5}, {"nut", "er", 0, 5}, {"es", "er", 0, 1}, {"e", "er", 0, 0},
        {"îz", "er", 1, 4}, {"é", "er", 4, -1}, {"eye", "er", 4, -1}, {"ant", "er", 5, -1},
        // -î
        {"îz", "î", 0, 4}, {"ans", "î", 0, 3}, {"èt", "î", 0, 5}, {"es", "î", 0, 1}, {"e", "î", 0, 0},
        {"éve", "î", 1, 0}, {"éves", "î", 1, 1}, {"éns", "î", 1, 3}, {"ént", "î", 1, 5}, {"ive", "î", 1, 0},
        {"rè", "î", 2, 0}, {"rès", "î", 2, 1}, {"rans", "î", 2, 3}, {"roz", "î", 2, 4}, {"ront", "î", 2, 5},
        {"reu", "î", 3, 0}, {"reut", "î", 3, 2}, {"ant", "î", 5, -1}, {"îye", "î", 4, -1},
        {"erè", "î", 2, 0}, {"erans", "î", 2, 3},
        // -i (fini)
        {"ixhans", "i", 0, 3}, {"ixhoz", "i", 0, 4}, {"ixhèt", "i", 0, 5}, {"ixhnut", "i", 0, 5}, {"is", "i", 0, 1}, {"it", "i", 0, 2},
        {"ixheu", "i", 1, 0}, {"ixheus", "i", 1, 1}, {"ixheut", "i", 1, 2}, {"ixhéns", "i", 1, 3}, {"ixhîz", "i", 1, 4}, {"ixhént", "i", 1, 5},
        {"irè", "i", 2, 0}, {"irès", "i", 2, 1}, {"irans", "i", 2, 3}, {"iroz", "i", 2, 4}, {"iront", "i", 2, 5},
        {"ireu", "i", 3, 0}, {"ireut", "i", 3, 2}, {"ixhant", "i", 5, -1}, {"iye", "i", 4, -1},
        // -e (vinde, mete)
        {"ans", "e", 0, 3}, {"oz", "e", 0, 4}, {"èt", "e", 0, 5}, {"s", "e", 0, 1}, {"", "e", 0, 0},
        {"eu", "e", 1, 0}, {"eut", "e", 1, 2}, {"éns", "e", 1, 3}, {"îz", "e", 1, 4}, {"ént", "e", 1, 5},
        {"rè", "e", 2, 0}, {"rans", "e", 2, 3}, {"reu", "e", 3, 0}, {"reut", "e", 3, 2},
        {"ou", "e", 4, -1}, {"owe", "e", 4, -1}, {"ant", "e", 5, -1},
    };
    for (const E& e : ends) {
        std::string end = e.end;
        if (!endsWith(w, end) || w.size() <= end.size() + 1) continue;
        std::string stem = w.substr(0, w.size() - end.size());
        std::vector<std::string> cands;
        std::string inf = e.inf;
        if (inf == "e") { cands = {stem + "e", stem.size() > 1 && stem.back() == 'e' ? stem : stem + "e"}; }
        else cands = {stem + inf};
        if (inf == "er" || inf == "î") {   // stems that lost an -e- before -rè (ovr-erè -> ovr-er)
            if (endsWith(stem, "e")) cands.push_back(stem.substr(0, stem.size() - 1) + inf);
        }
        for (auto& c : cands)
            if (gWaVerbs.count(c)) { out.push_back({c, e.tense, e.person}); break; }
        if (!out.empty()) break;
    }
    return out;
}

// ───────────── English morphology ─────────────

static std::string enBaseOfVerb(const std::string& lemma) {
    auto it = gIrr.find(lemma);
    if (it != gIrr.end()) return it->second.en;
    auto jt = gWaVerbEn.find(lemma);
    return jt != gWaVerbEn.end() ? jt->second : lemma;
}

static std::string enPast(const std::string& base) {
    // multi-word base ("come back"): inflect the first word
    size_t sp = base.find(' ');
    if (sp != std::string::npos) return enPast(base.substr(0, sp)) + base.substr(sp);
    auto it = gEnPast.find(base);
    if (it != gEnPast.end()) return it->second;
    if (endsWith(base, "e")) return base + "d";
    if (endsWith(base, "y") && base.size() > 2 && !std::strchr("aeiou", base[base.size() - 2])) return base.substr(0, base.size() - 1) + "ied";
    return base + "ed";
}

static std::string enPPart(const std::string& base) {
    size_t sp = base.find(' ');
    if (sp != std::string::npos) return enPPart(base.substr(0, sp)) + base.substr(sp);
    auto it = gEnPP.find(base);
    return it != gEnPP.end() ? it->second : enPast(base);
}

static std::string en3sg(const std::string& base) {
    size_t sp = base.find(' ');
    if (sp != std::string::npos) return en3sg(base.substr(0, sp)) + base.substr(sp);
    if (base == "be") return "is";
    if (base == "have") return "has";
    if (base == "can") return "can";
    if (endsWith(base, "s") || endsWith(base, "sh") || endsWith(base, "ch") || endsWith(base, "x") || endsWith(base, "o")) return base + "es";
    if (endsWith(base, "y") && base.size() > 2 && !std::strchr("aeiou", base[base.size() - 2])) return base.substr(0, base.size() - 1) + "ies";
    return base + "s";
}

static std::string enIng(const std::string& base) {
    size_t sp = base.find(' ');
    if (sp != std::string::npos) return enIng(base.substr(0, sp)) + base.substr(sp);
    if (base == "be") return "being";
    if (endsWith(base, "ie")) return base.substr(0, base.size() - 2) + "ying";
    if (endsWith(base, "e") && !endsWith(base, "ee")) return base.substr(0, base.size() - 1) + "ing";
    return base + "ing";
}

static const char* kEnSubj[6] = {"I", "you", "he", "we", "you", "they"};

static std::string enBeForm(int person, int tense) {
    if (tense == T_PAST || tense == T_IMPF) return (person == 0 || person == 2) ? "was" : "were";
    if (person == 0) return "am";
    if (person == 2) return "is";
    return "are";
}

// conjugate an English verb phrase for a person / tense / negation
static std::string enVerbPhrase(std::string base, int person, int tense, bool neg) {
    if (base.empty()) base = "do";
    bool third = person == 2;
    if (base == "be") {
        if (tense == T_FUT) return neg ? "will not be" : "will be";
        if (tense == T_COND) return neg ? "would not be" : "would be";
        return enBeForm(person, tense) + (neg ? " not" : "");
    }
    if (base == "can") {
        if (tense == T_PAST || tense == T_IMPF || tense == T_COND) return neg ? "could not" : "could";
        if (tense == T_FUT) return neg ? "will not be able to" : "will be able to";
        return neg ? "cannot" : "can";
    }
    switch (tense) {
        case T_FUT: return (neg ? "will not " : "will ") + base;
        case T_COND: return (neg ? "would not " : "would ") + base;
        case T_PAST: case T_IMPF: return neg ? "did not " + base : enPast(base);
        default: return neg ? std::string(third ? "does not " : "do not ") + base : (third ? en3sg(base) : base);
    }
}

// English verb lemmatiser: returns base and detected tense (T_PRES/T_PAST/T_GER/T_PP)
static std::string enLemma(const std::string& w, int& tense) {
    tense = T_PRES;
    auto it = gEnBaseOf.find(w);
    if (it != gEnBaseOf.end()) { tense = (gEnPast.count(it->second) && gEnPast[it->second] == w) ? T_PAST : T_PP; return it->second; }
    static const std::map<std::string, std::string> irr3 = {{"is", "be"}, {"am", "be"}, {"are", "be"}, {"has", "have"}, {"does", "do"}, {"goes", "go"}};
    auto i3 = irr3.find(w);
    if (i3 != irr3.end()) return i3->second;
    auto known = [&](const std::string& b) {   // is b an English verb we can translate?
        for (auto& kv : gWaVerbEn) if (kv.second == b) return true;
        for (auto& kv : gIrr) if (kv.second.en == b) return true;
        return false;
    };
    if (known(w)) return w;
    auto tryForms = [&](std::vector<std::string> c, int t) -> std::string {
        for (auto& x : c) if (!x.empty() && known(x)) { tense = t; return x; }
        return "";
    };
    std::string r;
    if (endsWith(w, "ying") && (r = tryForms({w.substr(0, w.size() - 4) + "ie"}, T_GER)) != "") return r;   // dying -> die
    if (endsWith(w, "ing")) {
        std::string s = w.substr(0, w.size() - 3);
        if ((r = tryForms({s, s + "e", s.size() > 2 && s[s.size() - 1] == s[s.size() - 2] ? s.substr(0, s.size() - 1) : ""}, T_GER)) != "") return r;
    }
    if (endsWith(w, "ied") && (r = tryForms({w.substr(0, w.size() - 3) + "y"}, T_PAST)) != "") return r;
    if (endsWith(w, "ed")) {
        std::string s = w.substr(0, w.size() - 2);
        if ((r = tryForms({s, s + "e", w.substr(0, w.size() - 1), s.size() > 2 && s[s.size() - 1] == s[s.size() - 2] ? s.substr(0, s.size() - 1) : ""}, T_PAST)) != "") return r;
    }
    if (endsWith(w, "ies") && (r = tryForms({w.substr(0, w.size() - 3) + "y"}, T_PRES)) != "") return r;
    if (endsWith(w, "es") && (r = tryForms({w.substr(0, w.size() - 2), w.substr(0, w.size() - 1)}, T_PRES)) != "") return r;
    if (endsWith(w, "s") && (r = tryForms({w.substr(0, w.size() - 1)}, T_PRES)) != "") return r;
    return "";
}

// ───────────── dictionary helpers for the generator ─────────────

struct WaWord { std::string wa, pos; };

// best Walloon word for an English word, preferring a part of speech: "v", "n" (m/f), "a"
static WaWord bestWa(const std::string& en, const std::string& want) {
    std::string q = fold(en);
    WaWord best{"", ""};
    int bestScore = -1;
    for (const Row& r : gRows) {
        if (r.flag || (r.wa.find(' ') != std::string::npos && want != "phrase")) continue;
        bool term = false;
        for (auto& t : (want == "v" ? r.enTermsTo : r.enTerms)) if (t == q) { term = true; break; }
        if (!term) continue;
        int s = 10;
        bool isN = r.pos == "m" || r.pos == "f" || r.pos == "fpl" || r.pos == "mpl";
        if (want == "v" && r.pos == "v") s += 5;
        if (want == "n" && isN) s += 5;
        if (want == "a" && r.pos == "a") s += 5;
        if (want == "n" && r.pos == "v") s -= 8;
        if (want != "v" && r.pos == "v") s -= 3;
        if (r.src == "fr-wa") s += 2;
        if (!r.ctx.empty()) s -= 1;
        s -= (int)r.enTerms.size() / 2;
        if (s > bestScore) { bestScore = s; best = {r.wa, r.pos}; }
    }
    return best;
}

static const std::map<std::string, std::string>& enVerbOverride() {
    static const std::map<std::string, std::string> m = {
        {"be", "esse"}, {"have", "aveur"}, {"go", "aler"}, {"do", "fé"}, {"make", "fé"}, {"say", "dire"},
        {"see", "vey"}, {"can", "poleur"}, {"want", "voleur"}, {"know", "sawè"}, {"take", "prinde"},
        {"come", "vini"}, {"put", "mete"}, {"drink", "boere"}, {"eat", "magnî"}, {"sleep", "doirmi"},
        {"read", "lére"}, {"write", "scrire"}, {"love", "inmer"}, {"like", "inmer"}, {"give", "diner"},
        {"speak", "cåzer"}, {"talk", "cåzer"}, {"understand", "comprinde"}, {"stay", "dimani"},
        {"sing", "tchanter"}, {"work", "ovrer"}, {"live", "viker"}, {"find", "trover"}, {"sell", "vinde"},
        {"finish", "fini"}, {"think", "pinser"}, {"come back", "rivni"}, {"wait", "rawårder"}, {"leave", "endaler"},
    };
    return m;
}

static std::string waVerbFor(const std::string& enBase) {
    auto& ov = enVerbOverride();
    auto it = ov.find(enBase);
    if (it != ov.end()) return it->second;
    WaWord w = bestWa("to " + enBase, "v");
    return w.wa;
}

// ───────────── English -> Walloon ─────────────

static std::string elide(std::vector<std::string>& out) {
    // join words, applying Walloon elision: dji/li/ti/ni/ki/si/mi/di before a vowel -> dj'/l'/t'/n'/k'/s'/m'/d'
    static const std::map<std::string, std::string> el = {
        {"dji", "dj'"}, {"li", "l'"}, {"ti", "t'"}, {"ni", "n'"}, {"ki", "k'"}, {"si", "s'"}, {"mi", "m'"}, {"di", "d'"}, {"el", "l'"}};
    std::string s;
    for (size_t i = 0; i < out.size(); ++i) {
        std::string w = out[i];
        if (w.empty()) continue;
        if (i + 1 < out.size()) {
            auto it = el.find(w);
            if (it != el.end() && startsVowel(out[i + 1])) { s += (s.empty() ? "" : " ") + it->second; continue; }
        }
        s += (s.empty() ? "" : " ") + w;
    }
    // tidy: "l' " keeps its space in rifondou; collapse double spaces
    return s;
}

static std::string feminise(const std::string& adj) {
    if (endsWith(adj, "e")) return adj;
    if (endsWith(adj, "eus")) return adj + "e";
    if (endsWith(adj, "é")) return adj + "ye";
    if (endsWith(adj, "î") || endsWith(adj, "i")) return adj + "ye";
    if (endsWith(adj, "ea")) return adj.substr(0, adj.size() - 2) + "ele";   // bea -> bele
    return adj + "e";
}

static std::string pluralWa(const std::string& n) {
    if (endsWith(n, "s") || endsWith(n, "x") || endsWith(n, "z")) return n;
    return n + "s";
}

static const std::map<std::string, std::string>& enIrrPlural() {
    static const std::map<std::string, std::string> m = {
        {"children", "child"}, {"men", "man"}, {"women", "woman"}, {"people", "person"}, {"feet", "foot"},
        {"teeth", "tooth"}, {"mice", "mouse"}, {"geese", "goose"}, {"sheep", "sheep"}, {"fish", "fish"}};
    return m;
}

struct NP { std::string text; bool fem = false; bool plural = false; bool pronoun = false; };

// build a Walloon noun phrase from English words [i, j)
static NP buildNP(const std::vector<std::string>& w, size_t i, size_t j, const std::string& prep, std::vector<std::string>& notes, bool subject = false) {
    NP np;
    std::string det, detWord;
    std::vector<std::string> adjs;
    std::string noun;
    for (size_t k = i; k < j; ++k) {
        const std::string& x = w[k];
        if (x == "the" || x == "a" || x == "an" || x == "this" || x == "that" || x == "these" || x == "those" || x == "my" ||
            x == "your" || x == "his" || x == "her" || x == "its" || x == "our" || x == "their" || x == "some") { det = x; continue; }
        if (k + 1 < j) adjs.push_back(x); else noun = x;
    }
    if (noun.empty() && !adjs.empty()) { noun = adjs.back(); adjs.pop_back(); }
    // noun
    std::string sg = noun;
    auto ip = enIrrPlural().find(noun);
    if (ip != enIrrPlural().end()) { sg = ip->second; np.plural = true; }
    WaWord nw = bestWa(sg, "n");
    if (nw.wa.empty() && endsWith(noun, "s")) {
        std::string s1 = noun.substr(0, noun.size() - 1), s2 = endsWith(noun, "ies") ? noun.substr(0, noun.size() - 3) + "y" : "",
                    s3 = endsWith(noun, "es") ? noun.substr(0, noun.size() - 2) : "";
        for (auto& c : {s1, s2, s3}) if (!c.empty() && (nw = bestWa(c, "n")).wa.size()) { np.plural = true; break; }
    }
    if (nw.wa.empty()) { nw.wa = "[" + noun + "]"; notes.push_back("no Walloon word for '" + noun + "'"); }
    np.fem = nw.pos == "f" || nw.pos == "fpl";
    if (det == "these" || det == "those") np.plural = true;
    std::string nWa = np.plural ? pluralWa(nw.wa) : nw.wa;
    // adjectives (Walloon puts them before the noun, like English)
    std::vector<std::string> aWa;
    for (auto& a : adjs) {
        WaWord aw = bestWa(a, "a");
        std::string s = aw.wa.empty() ? "[" + a + "]" : aw.wa;
        if (np.fem) s = feminise(s);
        if (np.plural) s = np.fem ? (endsWith(s, "e") ? s.substr(0, s.size() - 1) + "ès" : s) : pluralWa(s);
        aWa.push_back(s);
    }
    std::vector<std::string> out;
    std::string first = aWa.empty() ? nWa : aWa.front();
    // determiner (+ contraction with a/di)
    std::string art;
    if (det == "the") art = np.plural ? "les" : "li";
    else if (det == "a" || det == "an") art = np.fem ? "ene" : "on";
    else if (det == "my") art = np.plural ? "mes" : "mi";
    else if (det == "your") art = np.plural ? "vos" : "vosse";
    else if (det == "his" || det == "her" || det == "its") art = np.plural ? "ses" : "si";
    else if (det == "our") art = np.plural ? "nos" : "nosse";
    else if (det == "their") art = np.plural ? "leus" : "leu";
    else if (det == "this" || det == "that" || det == "these" || det == "those") art = np.plural ? "ces" : (np.fem ? "cisse" : (startsVowel(first) ? "cist" : "ci"));
    else if (det.empty() && subject) art = np.plural ? "les" : "li";   // generic subject: "dogs bark" -> les tchéns
    else if (det == "some" || det.empty()) {
        if (!prep.empty() && det.empty()) art = "";             // "in Liège", "with bread"
        else art = np.plural ? "des" : (np.fem ? "del" : (startsVowel(first) ? "del" : "do"));
    }
    std::string p = prep;
    if (p == "a" && art == "li") { art = np.fem || startsVowel(first) ? "al" : "å"; p = ""; }
    else if (p == "a" && art == "les") { art = "ås"; p = ""; }
    else if (p == "di" && art == "li") { art = np.fem || startsVowel(first) ? "del" : "do"; p = ""; }
    else if (p == "di" && art == "les") { art = "des"; p = ""; }
    else if (p == "di" && (art == "do" || art == "del" || art == "des")) { p = "di"; art = ""; }
    if (!p.empty()) out.push_back(p);
    if (!art.empty()) out.push_back(art);
    for (auto& a : aWa) out.push_back(a);
    out.push_back(nWa);
    if (det == "this" || det == "these") out.push_back("ci");
    if (det == "that" || det == "those") out.push_back("la");
    np.text = elide(out);
    return np;
}

struct GenResult { std::string text; std::vector<std::string> notes; };

static GenResult englishToWalloon(const std::string& sentence) {
    GenResult g;
    // tokenise + expand contractions
    std::string s = lower(sentence);
    bool question = s.find('?') != std::string::npos;
    std::vector<std::pair<std::string, std::string>> con = {
        {"won't", "will not"}, {"can't", "can not"}, {"cannot", "can not"}, {"n't", " not"}, {"i'm", "i am"},
        {"you're", "you are"}, {"we're", "we are"}, {"they're", "they are"}, {"it's", "it is"}, {"he's", "he is"},
        {"she's", "she is"}, {"'ll", " will"}, {"'ve", " have"}, {"'d", " would"}, {"’", "'"}};
    for (auto& c : con) { size_t p; while ((p = s.find(c.first)) != std::string::npos) s.replace(p, c.first.size(), c.second); }
    std::vector<std::string> w;
    {
        std::string cur;
        for (char ch : s) {
            if (std::isalnum((unsigned char)ch) || (unsigned char)ch >= 0x80 || ch == '-' || ch == '\'') cur += ch;
            else { if (!cur.empty()) w.push_back(cur); cur.clear(); }
        }
        if (!cur.empty()) w.push_back(cur);
    }
    if (w.empty()) return g;

    static const std::map<std::string, std::pair<int, std::string>> subj = {
        {"i", {0, "dji"}}, {"you", {4, "vos"}}, {"he", {2, "i"}}, {"she", {2, "ele"}}, {"it", {2, "i"}},
        {"we", {3, "nos"}}, {"they", {5, "i"}}};
    static const std::map<std::string, std::string> objPro = {
        {"me", "mi"}, {"you", "vos"}, {"him", "el"}, {"her", "el"}, {"it", "el"}, {"us", "nos"}, {"them", "les"}};
    static const std::map<std::string, std::string> whWords = {
        {"what", "cwè"}, {"where", "wice"}, {"when", "cwand"}, {"how", "comint"}, {"why", "pocwè"}, {"who", "kî"}};
    static const std::map<std::string, std::string> preps = {
        {"to", "a"}, {"at", "a"}, {"of", "di"}, {"from", "di"}, {"in", "dins"}, {"into", "dins"}, {"with", "avou"},
        {"for", "po"}, {"on", "so"}, {"without", "sins"}, {"under", "dizo"}, {"near", "dilé"}, {"after", "après"}, {"before", "divant"}};
    static const std::set<std::string> dets = {"the", "a", "an", "this", "that", "these", "those", "my", "your", "his", "her", "its", "our", "their", "some"};

    // imperative: "sing!", "don't sing", "let's sing"
    {
        size_t k = 0;
        bool negI = false, letUs = false;
        if (w.size() >= 2 && w[0] == "do" && w[1] == "not") { negI = true; k = 2; }
        if (w.size() >= 2 && w[0] == "let" && (w[1] == "us" || w[1] == "'s" || w[1] == "s")) { letUs = true; k = 2; }
        if (w.size() >= 1 && w[0] == "let's") { letUs = true; k = 1; }
        int tt;
        bool exclaim = sentence.find('!') != std::string::npos;
        auto nounPos = [&](const std::string& x) { std::string p = bestWa(x, "n").pos; return p == "m" || p == "f"; };
        if (k < w.size() && !subj.count(w[k]) && !enLemma(w[k], tt).empty() && tt == T_PRES && (exclaim || negI || letUs) &&
            !nounPos(w[k])) {
            std::string inf = waVerbFor(enLemma(w[k], tt));
            if (!inf.empty()) {
                Verb v = conjugate(inf);
                int p = letUs ? 3 : 4;
                std::vector<std::string> out;
                if (negI) out.push_back("ni");
                out.push_back(v.f[0].size() == 6 ? v.f[0][p] : inf);
                if (negI) out.push_back("nén");
                if (k + 1 < w.size()) out.push_back(buildNP(w, k + 1, w.size(), "", g.notes).text);
                g.text = elide(out);
                if (!g.text.empty()) g.text[0] = (char)std::toupper((unsigned char)g.text[0]);
                g.text += " !";
                return g;
            }
        }
    }
    size_t i = 0;
    std::string wh;
    if (whWords.count(w[0])) { wh = whWords.at(w[0]); ++i; }
    bool inverted = false;
    // question inversion: (do|does|did|will|can|is|are|am|was|were) + subject ...
    int tense = T_PRES, person = 2;
    bool neg = false, progressive = false, modalCan = false, modalWant = false, goingTo = false, perfect = false;
    std::string beComplementMode;   // "be" + adjective / noun / idiom
    auto isAux = [](const std::string& x) {
        return x == "do" || x == "does" || x == "did" || x == "will" || x == "would" || x == "can" || x == "could" || x == "am" ||
               x == "is" || x == "are" || x == "was" || x == "were" || x == "have" || x == "has" || x == "had";
    };
    std::string auxFront;
    if (i < w.size() && isAux(w[i]) && i + 1 < w.size() && (subj.count(w[i + 1]) || dets.count(w[i + 1]))) { auxFront = w[i]; ++i; inverted = true; }

    // subject
    std::string subjWa;
    bool subjFem = false;
    if (i < w.size() && subj.count(w[i])) { person = subj.at(w[i]).first; subjWa = subj.at(w[i]).second; subjFem = w[i] == "she"; ++i; }
    else {
        // noun-phrase subject: up to the first auxiliary or verb
        size_t j = i;
        while (j < w.size()) {
            int tt;
            if (isAux(w[j])) break;
            if (j > i && !dets.count(w[j]) && !enLemma(w[j], tt).empty() && bestWa(w[j], "a").wa.empty()) break;
            ++j;
        }
        if (j > i) {
            NP np = buildNP(w, i, j, "", g.notes, true);
            subjWa = np.text; person = np.plural ? 5 : 2; subjFem = np.fem;
            i = j;
        }
    }
    tense = T_PRES;
    std::string aux = auxFront;
    if (aux.empty() && i < w.size() && isAux(w[i])) { aux = w[i]; ++i; }
    if (i < w.size() && w[i] == "not") { neg = true; ++i; }
    // future perfect / conditional perfect: will have + pp, would have + pp
    if ((aux == "will" || aux == "would") && i < w.size() && w[i] == "have" && i + 1 < w.size()) {
        int tt; if (!enLemma(w[i + 1], tt).empty() && (tt == T_PP || tt == T_PAST)) { perfect = true; ++i; }
    }
    if (aux == "will") tense = T_FUT;
    else if (aux == "would") tense = T_COND;
    else if (aux == "did") tense = T_PAST;
    else if (aux == "can") modalCan = true;
    else if (aux == "could") { modalCan = true; tense = T_COND; }
    else if (aux == "have" || aux == "has") perfect = true;
    else if (aux == "had") { perfect = true; tense = T_IMPF; }
    else if (aux == "was" || aux == "were") tense = T_IMPF;
    // "going to" + verb
    if ((aux == "am" || aux == "is" || aux == "are") && i + 1 < w.size() && w[i] == "going" && w[i + 1] == "to") {
        int tt;
        bool verbNext = i + 2 < w.size() && !enLemma(w[i + 2], tt).empty() && w[i + 2] != "the";
        if (verbNext) { goingTo = true; i += 2; }
        else { w[i] = "go"; }      // "going to Liège" -> aler a Lidje
    }
    if (i + 1 < w.size() && w[i] == "used" && w[i + 1] == "to") { tense = T_IMPF; i += 2; }
    if (i < w.size() && w[i] == "want" && i + 1 < w.size() && w[i + 1] == "to") { modalWant = true; i += 2; }
    if (i < w.size() && (w[i] == "wants" || w[i] == "wanted") && i + 1 < w.size() && w[i + 1] == "to") { modalWant = true; if (w[i] == "wanted") tense = T_PAST; i += 2; }
    if (i < w.size() && w[i] == "not") { neg = true; ++i; }

    // object pronouns placed before the verb
    std::vector<std::string> clitics;
    // main verb
    std::string vBase;
    int vt = T_PRES;
    bool beMain = false;
    if (i < w.size() && objPro.count(w[i]) && aux.empty()) { /* "you me"? ignore */ }
    if (i < w.size()) {
        std::string l = enLemma(w[i], vt);
        if (!l.empty()) { vBase = l; ++i; }
    }
    if (vBase.empty() && (aux == "am" || aux == "is" || aux == "are" || aux == "was" || aux == "were")) { vBase = "be"; beMain = true; }
    if (vBase.empty() && (aux == "have" || aux == "has" || aux == "had") && !perfect) vBase = "have";
    if (vBase.empty() && perfect) { vBase = "have"; perfect = false; }
    if (vBase.empty()) { vBase = "be"; beMain = true; }
    if (vt == T_PAST && aux.empty()) tense = T_PAST;
    if (vt == T_GER && (aux == "am" || aux == "is" || aux == "are")) progressive = true;
    if (vt == T_GER && (aux == "was" || aux == "were")) tense = T_IMPF;
    if (vBase == "be" && aux.empty() && vt == T_PAST) tense = T_IMPF;   // was/were -> esteu
    if (vBase == "be" && !aux.empty() && !beMain) {}                     // "is being"
    // objects (pronoun)
    if (i < w.size() && objPro.count(w[i]) && !(vBase == "be")) { clitics.push_back(objPro.at(w[i])); ++i; }

    // idioms with be: be hungry/thirsty/afraid/cold/hot
    std::string idiomRest;
    if (vBase == "be" && i < w.size()) {
        static const std::map<std::string, std::string> beIdiom = {
            {"hungry", "fwin"}, {"thirsty", "soe"}, {"afraid", "peu"}, {"scared", "peu"}, {"cold", "frèd"}, {"hot", "tchôd"}};
        auto bi = beIdiom.find(w[i]);
        if (bi != beIdiom.end() && w.size() == i + 1) { vBase = "have"; idiomRest = bi->second; ++i; }
    }

    // Walloon verb
    std::string inf = waVerbFor(vBase);
    if (inf.empty()) { g.notes.push_back("no Walloon verb for '" + vBase + "'"); inf = "[" + vBase + "]"; }
    int wTense = tense;
    std::vector<std::string> out;
    bool whBe = !wh.empty() && vBase == "be" && !perfect && !goingTo;
    if (!wh.empty() && !whBe) { out.push_back(wh); out.push_back("ki"); }
    else if (whBe) out.push_back(wh);
    else if (question || inverted) { out.push_back("est"); out.push_back("ç'"); out.push_back("ki"); }
    if (!whBe) out.push_back(subjWa);
    if (neg) out.push_back("n'");
    for (auto& c : clitics) out.push_back(c);

    auto finite = [&](const std::string& lemma, int t) -> std::string {
        Verb v = conjugate(lemma);
        int tt = (t == T_PAST) ? T_PRES : t;
        if (tt < 0 || tt > 3 || v.f[tt].size() < 6) return lemma;
        return v.f[tt][person];
    };
    std::string nonFinite;
    if (goingTo) { out.push_back(finite("aler", T_PRES)); nonFinite = inf; }
    else if (modalCan) { out.push_back(finite("poleur", tense == T_COND ? T_COND : T_PRES)); nonFinite = inf; }
    else if (modalWant) {
        if (tense == T_PAST) { out.push_back(finite("aveur", T_PRES)); nonFinite = conjugate("voleur").pp + " " + inf; }
        else { out.push_back(finite("voleur", T_PRES)); nonFinite = inf; }
    }
    else if (perfect || (tense == T_PAST && !(vBase == "be"))) {
        Verb v = conjugate(inf);
        int at = tense == T_IMPF ? T_IMPF : tense == T_FUT ? T_FUT : tense == T_COND ? T_COND : T_PRES;
        out.push_back(finite("aveur", at));
        nonFinite = v.pp.empty() ? inf : v.pp;
    } else {
        out.push_back(finite(inf, wTense == T_PAST ? T_IMPF : wTense));
    }
    if (whBe) out.push_back(subjWa);
    if (neg) out.push_back("nén");
    if (!nonFinite.empty()) out.push_back(nonFinite);
    if (!idiomRest.empty()) out.push_back(idiomRest);

    // rest of the sentence: objects, prepositional phrases, adverbs
    while (i < w.size()) {
        const std::string& x = w[i];
        if (x == "not") { ++i; continue; }
        if (objPro.count(x) && x != "you") { out.push_back(objPro.at(x)); ++i; continue; }
        auto ef = gEnFunc.find(x);
        std::string prep;
        if (preps.count(x)) { prep = preps.at(x); ++i; }
        // noun phrase?
        size_t j = i;
        while (j < w.size() && !preps.count(w[j]) && !(gEnFunc.count(w[j]) && !dets.count(w[j])) && w[j] != "and") ++j;
        if (j > i) {
            // adjective after be with no determiner: predicate adjective
            if (vBase == "be" && prep.empty() && !dets.count(w[i]) && j == i + 1 && !bestWa(w[i], "a").wa.empty()) {
                std::string a = bestWa(w[i], "a").wa;
                if (subjFem) a = feminise(a);                                   // mi måjhon est grande
                if (person == 3 || person == 5) a = subjFem && endsWith(a, "e") ? a.substr(0, a.size() - 1) + "es" : pluralWa(a);
                out.push_back(a);
                i = j;
                continue;
            }
            // proper noun / place name: keep as is when unknown
            if (j == i + 1 && prep != "" && bestWa(w[i], "n").wa.empty()) {
                if (!prep.empty()) out.push_back(prep);
                std::string nm = w[i]; nm[0] = (char)std::toupper((unsigned char)nm[0]);
                auto hits = std::vector<Hit>();
                out.push_back(nm);
                i = j;
                continue;
            }
            NP np = buildNP(w, i, j, prep, g.notes);
            out.push_back(np.text);
            i = j;
            continue;
        }
        if (!prep.empty()) { out.push_back(prep); continue; }
        if (ef != gEnFunc.end()) { out.push_back(ef->second); ++i; continue; }
        out.push_back("[" + x + "]");
        ++i;
    }
    // predicate adjective agreement with a feminine subject
    g.text = elide(out);
    if (!g.text.empty()) g.text[0] = (char)std::toupper((unsigned char)g.text[0]);
    g.text += question || !wh.empty() || inverted ? " ?" : ".";
    if (progressive) g.notes.push_back("progressive rendered with the simple present (Walloon has no -ing tense)");
    return g;
}

// ───────────── Walloon -> English ─────────────

static std::vector<std::string> waTokens(const std::string& line) {
    std::string s = lower(line);
    for (size_t p; (p = s.find("’")) != std::string::npos;) s.replace(p, std::string("’").size(), "'");
    std::vector<std::string> t;
    std::string cur;
    auto flush = [&]() { if (!cur.empty()) t.push_back(cur); cur.clear(); };
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '\'') { cur += c; flush(); continue; }   // dj' t' l' n' ...
        if (c == ' ' || c == ',' || c == '.' || c == '!' || c == '?' || c == ';' || c == ':' || c == '"') { flush(); continue; }
        cur += c;
    }
    flush();
    return t;
}

struct W2E { std::string text; std::vector<std::string> notes; };

static bool isNounWord(const std::string& w) {
    static std::set<std::string> nouns;
    if (nouns.empty())
        for (auto& r : gRows) if (!r.flag && (r.pos == "m" || r.pos == "f")) nouns.insert(lower(r.wa));
    return nouns.count(w) > 0;
}

static W2E walloonToEnglish(const std::string& line, const Opts& o) {
    W2E res;
    auto t = waTokens(line);
    std::vector<std::string> out;
    int person = -1;
    std::string subjEn;
    bool neg = false;
    std::vector<std::string> pendingObj;
    bool question = line.find('?') != std::string::npos;
    bool exclaim = false;
    bool verbDone = false;
    bool npPlural = false;     // last determiner was plural (les, des, mes...)
    bool whQ = false;

    auto role = [&](const std::string& x, const std::string& pref) -> std::pair<std::string, std::string> {
        auto r = gFuncAll.equal_range(x);
        for (auto it = r.first; it != r.second; ++it) if (it->second.second.rfind(pref, 0) == 0) return it->second;
        return {"", ""};
    };
    static const std::set<std::string> clit = {"m'", "mi", "t'", "ti", "l'", "el", "les", "lyi", "vs", "vos", "nos", "nn'", "n'", "ni", "s'", "si", "î", "end", "nd"};
    auto nextVerb = [&](size_t k) {   // skip object clitics and negation
        while (k < t.size() && clit.count(t[k]) && analyseVerb(t[k]).empty()) ++k;
        return k < t.size() && !analyseVerb(t[k]).empty();
    };


    for (size_t i = 0; i < t.size(); ++i) {
        const std::string& x = t[i];
        // "est ç' ki" question marker
        if (x == "est" && i + 2 < t.size() && t[i + 1] == "ç'" && (t[i + 2] == "ki" || t[i + 2] == "k'")) { question = true; whQ = true; i += 2; continue; }
        // subject pronoun (only if a verb follows)
        auto sr = role(x, "subj");
        if (!sr.second.empty() && person < 0 && nextVerb(i + 1)) {
            static const std::map<std::string, int> pn = {{"subj1", 0}, {"subj2", 1}, {"subj3", 2}, {"subj3f", 2}, {"subj3o", 2}, {"subj4", 3}, {"subj5", 4}};
            person = pn.count(sr.second) ? pn.at(sr.second) : 2;
            subjEn = sr.first;
            continue;
        }
        // negation
        if (x == "n'" || x == "ni") { neg = true; continue; }
        if ((x == "nén" || x == "nin") && !out.empty()) { continue; }
        // object clitics before the verb
        if (person >= 0 && (x == "m'" || x == "mi" || x == "l'" || x == "el" || x == "les" || x == "lyi" || x == "vs" || x == "vos" || x == "nos" || x == "t'" || x == "ti" || x == "s'" || x == "si") && nextVerb(i + 1) && !(isNounWord(t[i + 1]) && analyseVerb(t[i + 1]).empty())) {
            static const std::map<std::string, std::string> oe = {
                {"m'", "me"}, {"mi", "me"}, {"l'", "it"}, {"el", "it"}, {"les", "them"}, {"lyi", "him"}, {"vs", "you"}, {"vos", "you"}, {"nos", "us"}, {"t'", "you"}, {"ti", "you"}, {"s'", "himself"}, {"si", "himself"}};
            pendingObj.push_back(oe.at(x));
            continue;
        }
        // verb
        auto an = analyseVerb(x);
        bool expectVerb = person >= 0 && !verbDone;
        bool nounSubject = person < 0 && !out.empty() && !verbDone;   // "li tchén magne"
        if (!an.empty() && (expectVerb || nounSubject || (role(x, "art").second.empty() && role(x, "prep").second.empty() && role(x, "det").second.empty()))) {
            VForm vf = an.front();
            for (auto& a : an) if (person >= 0 && a.person == person) { vf = a; break; }
            bool imperative = person < 0 && out.empty() && (vf.person == 4 || vf.person == 3 || vf.person == 1) && vf.tense == T_PRES;
            if (imperative) {
                std::string base0 = enBaseOfVerb(vf.lemma);
                out.push_back((vf.person == 3 ? std::string("let's ") : std::string("")) + (neg ? "don't " : "") + base0);
                neg = false; verbDone = true;
                if (i + 1 < t.size() && (t[i + 1] == "nén" || t[i + 1] == "nin")) ++i;
                question = false; exclaim = true;
                continue;
            }
            if (person < 0 && nounSubject) {
                // noun subject already written: 3rd person, no pronoun
                person = npPlural ? 5 : 2;
                for (auto& a : an) if (a.person == person) { vf = a; break; }
                subjEn = "";
            } else if (person < 0) {
                person = vf.person >= 0 ? vf.person : 2;
                subjEn = (person == 2) ? "he" : (person == 5 ? "they" : kEnSubj[person]);
                if (vf.person == 2 || vf.person == 5) subjEn = vf.person == 5 ? "they" : "it";
            }
            if (vf.person == 5 && subjEn == "he") subjEn = "they";
            if (vf.person >= 0 && person != vf.person && person >= 0 && !(person == 2 && vf.person == 5)) {}
            // person: from the subject pronoun when known (regular -e endings serve dji and i alike)
            int p = person >= 0 ? person : (vf.person >= 0 ? vf.person : 2);
            for (auto& a : an) if (person == 2 && a.person == 5 && subjEn == "he") { p = 5; subjEn = "they"; vf = a; break; }
            if (subjEn == "they") p = 5;
            if (subjEn.empty() && (person == 2 || person == 5)) p = person;
            verbDone = true;
            int tense = vf.tense;
            std::string lemma = vf.lemma;
            size_t used = 0;
            // passé composé: aveur/awè + participle  -> past
            std::string mainLemma = lemma;
            int auxTense = tense;
            if ((lemma == "aveur" || lemma == "awè") && tense <= T_COND) {
                size_t k = i + 1;
                bool n2 = false;
                if (k < t.size() && (t[k] == "nén" || t[k] == "nin")) { n2 = true; ++k; }
                if (k < t.size()) {
                    auto pa = analyseVerb(t[k]);
                    for (auto& a : pa)
                        if (a.tense == T_PP || (a.tense == T_INF && conjugate(a.lemma).pp == t[k])) {
                            mainLemma = a.lemma; tense = auxTense == T_PRES ? T_PAST : 100 + auxTense; used = k - i; if (n2) neg = true; break;
                        }
                }
            }
            // aler + infinitive -> going to
            std::string goingTo;
            if (lemma == "aler" && tense == T_PRES && i + 1 < t.size()) {
                size_t k = i + 1;
                if (t[k] == "nén") { neg = true; ++k; }
                if (k < t.size()) for (auto& a : analyseVerb(t[k])) if (a.tense == T_INF) { goingTo = enBaseOfVerb(a.lemma); used = k - i; break; }
            }
            // modal poleur/voleur + infinitive
            std::string modalInf;
            if ((mainLemma == "poleur" || mainLemma == "voleur") && i + used + 1 < t.size()) {
                size_t k = i + used + 1;
                if (t[k] == "nén") { neg = true; ++k; }
                if (k < t.size()) for (auto& a : analyseVerb(t[k])) if (a.tense == T_INF) { modalInf = enBaseOfVerb(a.lemma); used = k - i; break; }
            }
            // negation right after the verb
            if (i + used + 1 < t.size() && (t[i + used + 1] == "nén" || t[i + used + 1] == "nin")) { neg = true; ++used; }
            // idiom: lemma + following words
            std::string idiomEn;
            for (auto& id : gIdioms) {
                auto parts = split(id.first, " ");
                if (parts[0] != mainLemma) continue;
                size_t k = i + used + 1, m = 1;
                while (m < parts.size() && k < t.size() && fold(t[k]) == fold(parts[m])) { ++k; ++m; }
                if (m == parts.size()) { idiomEn = id.second; used = k - i - 1; break; }
            }
            std::string base = !idiomEn.empty() ? idiomEn : enBaseOfVerb(mainLemma);
            std::string vp;
            if (!goingTo.empty()) vp = enBeForm(p, T_PRES) + (neg ? " not" : "") + " going to " + goingTo;
            else if (!modalInf.empty()) vp = (mainLemma == "poleur" ? enVerbPhrase("can", p, tense, neg) : enVerbPhrase("want", p, tense, neg) + " to") + " " + modalInf;
            else if (tense >= 100) {   // compound: had / will have / would have + participle
                int at = tense - 100;
                std::string aux = at == T_IMPF ? "had" : at == T_FUT ? "will have" : "would have";
                if (neg) aux = at == T_IMPF ? "had not" : at == T_FUT ? "will not have" : "would not have";
                std::string b0 = split(base, " ")[0], rest = base.size() > b0.size() ? base.substr(b0.size()) : "";
                vp = aux + " " + enPPart(b0) + rest;
            }
            else if (tense == T_IMPF && base != "be" && base != "have" && base != "can" && base != "want" && base != "know") {
                std::string b0 = split(base, " ")[0], rest = base.size() > b0.size() ? base.substr(b0.size()) : "";
                vp = enBeForm(p, T_IMPF) + (neg ? " not " : " ") + enIng(b0) + rest;
            }
            else if (tense == T_PP) vp = enPast(base);
            else if (tense == T_GER) vp = enIng(base);
            else if (tense == T_INF) vp = "to " + base;
            else {
                // "be X" idioms keep "be" inflected
                std::string b0 = split(base, " ")[0];
                std::string rest = base.size() > b0.size() ? base.substr(b0.size()) : "";
                vp = enVerbPhrase(b0, p, tense, neg) + rest;
            }
            bool wantQ = !modalInf.empty() && mainLemma == "voleur";
            if (whQ && !subjEn.empty() && goingTo.empty() && (modalInf.empty() || wantQ) && base != "be" && (tense == T_PRES || tense == T_PAST)) {
                std::string doAux = tense == T_PAST ? "did" : (p == 2 ? "does" : "do");
                out.push_back(doAux + (neg ? " not" : ""));
                out.push_back(subjEn);
                out.push_back(wantQ ? "want to " + modalInf : base);
            } else {
                if (!subjEn.empty()) {
                    if (subjEn == "I" && vp.rfind("is", 0) == 0) vp = "am" + vp.substr(2);
                    out.push_back(subjEn);
                }
                out.push_back(vp);
            }
            for (auto& ob : pendingObj) out.push_back(ob);
            pendingObj.clear();
            neg = false;
            subjEn.clear();
            i += used;
            continue;
        }
        if ((x == "ki" || x == "k'") && i > 0 && gFunc.count(t[i - 1]) && gFunc.at(t[i - 1]).second == "q") { whQ = true; person = -1; verbDone = false; continue; }
        if (x == "et" || x == "mins" || x == "paski" || x == "ki" || x == "k'" || x == "cwand" || x == "si") { person = -1; verbDone = false; npPlural = false; }
        if (x == "les" || x == "des" || x == "mes" || x == "tes" || x == "ses" || x == "nos" || x == "vos" || x == "leus" || x == "ces" || x == "ås") npPlural = true;
        if (x == "li" || x == "l'" || x == "on" || x == "ene" || x == "mi" || x == "si" || x == "nosse" || x == "vosse" || x == "leu" || x == "do" || x == "del" || x == "å" || x == "al") npPlural = false;
        if (x == "l'" && !nextVerb(i + 1)) { out.push_back("the"); continue; }
        // possessive determiner before a noun: nos/vos/mi/ti/si and elided m'/t'/s'
        {
            static const std::map<std::string, std::string> detEn = {
                {"nos", "our"}, {"vos", "your"}, {"mi", "my"}, {"ti", "your"}, {"si", "his"}, {"m'", "my"}, {"t'", "your"}, {"s'", "his"}};
            auto d = detEn.find(x);
            if (d != detEn.end() && i + 1 < t.size() && !gFunc.count(t[i + 1]) && (!nextVerb(i + 1) || (isNounWord(t[i + 1]) && verbDone))) {
                out.push_back(d->second);
                if (x == "nos" || x == "vos") npPlural = true;
                continue;
            }
        }
        // function word
        auto f = gFunc.find(x);
        if (f != gFunc.end()) {
            std::string en = f->second.first;
            const std::string& r = f->second.second;
            if (r.rfind("det", 0) == 0 || r == "art" || r == "prep" || r == "conj" || r == "adv" || r == "q" || r.rfind("subj", 0) == 0) {
                if (x == "on") en = "a";
                if (x == "do" || x == "del") en = (i > 0 && !out.empty() && out.back() != "of") ? "some" : "of the";
                if ((x == "do" || x == "del") && !out.empty() && (out.back().find(' ') != std::string::npos || out.back() == "eat" || true)) en = "some";
                if (x == "des") en = "some";
                out.push_back(en);
                continue;
            }
        }
        if (x == "on") { out.push_back("a"); continue; }
        if (x == "la" || x == "ci" || x == "cial" || x == "chal") { if (!out.empty() && (out.back() == "this" || out.back() == "that")) continue; }
        // dictionary word
        Opts o2 = o; o2.from = L_WA; o2.to = L_EN; o2.all = false; o2.fuzzy = false;
        auto hits = lookup(x, o2);
        for (const char* suf : {"s", "es", "e", "ye", "ès"}) {
            if (!hits.empty() && hits.front().score >= 90) break;
            if (endsWith(x, suf) && x.size() > std::strlen(suf) + 2) {
                auto h2 = lookup(x.substr(0, x.size() - std::strlen(suf)), o2);
                if (!h2.empty() && h2.front().score >= 90) hits = h2;
            }
        }
        if (hits.empty()) { o2.fuzzy = o.fuzzy; hits = lookup(x, o2); }
        if (!hits.empty()) {
            // among the best-scoring hits prefer the one whose French word is closest to the Walloon (cognate)
            int top = hits.front().score;
            size_t bi = 0, bd = SIZE_MAX;
            for (size_t h = 0; h < hits.size() && hits[h].score == top; ++h) {
                std::string fr = fold(hits[h].r->fr);
                size_t par = fr.find(" (");
                if (par != std::string::npos) fr = fr.substr(0, par);
                size_t d = levenshtein(toU32(fold(hits[h].r->wa)), toU32(fr)) * 2 + (hits[h].r->src == "fr-wa" ? 0 : 1);
                if (d < bd) { bd = d; bi = h; }
            }
            std::swap(hits[0], hits[bi]);
            std::string en = split(hits.front().r->en, "; ").front();
            size_t par = en.find(" (");
            if (par != std::string::npos) en = en.substr(0, par);
            if (en.rfind("to ", 0) == 0) en = en.substr(3);
            bool isNoun = hits.front().r->pos == "m" || hits.front().r->pos == "f";
            if (isNoun && npPlural && lower(hits.front().r->wa) != x && en.find(' ') == std::string::npos) {
                static const std::map<std::string, std::string> ip = {{"child", "children"}, {"man", "men"}, {"woman", "women"}, {"foot", "feet"}, {"tooth", "teeth"}, {"mouse", "mice"}};
                en = ip.count(en) ? ip.at(en) : (endsWith(en, "y") ? en.substr(0, en.size() - 1) + "ies" : (endsWith(en, "s") || endsWith(en, "sh") || endsWith(en, "ch") ? en + "es" : en + "s"));
            }
            out.push_back(en + (hits.front().via == "~" ? "(?)" : ""));
        } else out.push_back("[" + x + "]");
    }
    std::string s;
    for (auto& w : out) if (!w.empty()) s += (s.empty() ? "" : " ") + w;
    if (!s.empty()) s[0] = (char)std::toupper((unsigned char)s[0]);
    if (question && !s.empty()) s += "?";
    else if (exclaim && !s.empty()) s += "!";
    else if (!s.empty()) s += ".";
    res.text = s;
    return res;
}

// conjugation table for --conj
static void printConjugation(const std::string& inf) {
    Verb v = conjugate(inf);
    if (v.f[0].size() < 6) { std::cout << inf << ": not a verb I can conjugate (try the infinitive, e.g. tchanter)\n"; return; }
    static const char* pron[6] = {"dji", "ti", "i/ele", "nos", "vos", "i"};
    static const char* tn[4] = {"present", "imperfect", "future", "conditional"};
    std::cout << inf << "  (" << (v.cls == "irr" ? "irregular" : "class -" + v.cls) << (v.en.empty() ? "" : ", to " + v.en) << ")\n";
    std::printf("  %-8s", "");
    for (int t = 0; t < 4; ++t) std::printf("%-16s", tn[t]);
    std::cout << '\n';
    for (int p = 0; p < 6; ++p) {
        std::cout << "  " << pron[p];
        for (int pad = (int)toU32(pron[p]).size(); pad < 8; ++pad) std::cout << ' ';
        for (int t = 0; t < 4; ++t) {
            std::string f = v.f[t][p];
            std::cout << f;
            for (int pad = (int)toU32(f).size(); pad < 16; ++pad) std::cout << ' ';
        }
        std::cout << '\n';
    }
    std::cout << "  past participle: " << v.pp << "   gerund: " << v.ger << "   perfect: dj' a " << v.pp << '\n';
    if (v.cls == "î") std::cout << "  (imperfect of -î verbs is approximate: -éve in Namur, -îve in Liège)\n";
}
