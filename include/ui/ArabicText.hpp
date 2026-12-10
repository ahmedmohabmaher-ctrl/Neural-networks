#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ArabicText {

    struct Forms { uint32_t iso, fin, ini, med; };

    inline const std::unordered_map<uint32_t, Forms>& getForms() {
        static const std::unordered_map<uint32_t, Forms> table = {
            {0x0621, {0xFE80, 0xFE80, 0, 0}},
            {0x0622, {0xFE81, 0xFE82, 0, 0}},
            {0x0623, {0xFE83, 0xFE84, 0, 0}},
            {0x0624, {0xFE85, 0xFE86, 0, 0}},
            {0x0625, {0xFE87, 0xFE88, 0, 0}},
            {0x0626, {0xFE89, 0xFE8A, 0xFE8B, 0xFE8C}},
            {0x0627, {0xFE8D, 0xFE8E, 0, 0}},
            {0x0628, {0xFE8F, 0xFE90, 0xFE91, 0xFE92}},
            {0x0629, {0xFE93, 0xFE94, 0, 0}},
            {0x062A, {0xFE95, 0xFE96, 0xFE97, 0xFE98}},
            {0x062B, {0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}},
            {0x062C, {0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0}},
            {0x062D, {0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}},
            {0x062E, {0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}},
            {0x062F, {0xFEA9, 0xFEAA, 0, 0}},
            {0x0630, {0xFEAB, 0xFEAC, 0, 0}},
            {0x0631, {0xFEAD, 0xFEAE, 0, 0}},
            {0x0632, {0xFEAF, 0xFEB0, 0, 0}},
            {0x0633, {0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}},
            {0x0634, {0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8}},
            {0x0635, {0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC}},
            {0x0636, {0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}},
            {0x0637, {0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}},
            {0x0638, {0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8}},
            {0x0639, {0xFEC9, 0xFECA, 0xFECB, 0xFECC}},
            {0x063A, {0xFECD, 0xFECE, 0xFECF, 0xFED0}},
            {0x0640, {0x0640, 0x0640, 0x0640, 0x0640}},
            {0x0641, {0xFED1, 0xFED2, 0xFED3, 0xFED4}},
            {0x0642, {0xFED5, 0xFED6, 0xFED7, 0xFED8}},
            {0x0643, {0xFED9, 0xFEDA, 0xFEDB, 0xFEDC}},
            {0x0644, {0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}},
            {0x0645, {0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}},
            {0x0646, {0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8}},
            {0x0647, {0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}},
            {0x0648, {0xFEED, 0xFEEE, 0, 0}},
            {0x0649, {0xFEEF, 0xFEF0, 0, 0}},
            {0x064A, {0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4}}
        };
        return table;
    }

    inline bool isDiacritic(uint32_t cp) {
        return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670;
    }

    inline bool isArabicLetter(uint32_t cp) {
        return getForms().count(cp) > 0;
    }

    inline bool joinsNext(uint32_t cp) {
        auto it = getForms().find(cp);
        return it != getForms().end() && it->second.ini != 0;
    }

    inline std::vector<uint32_t> utf8ToCodepoints(const std::string& s) {
        std::vector<uint32_t> out;
        size_t i = 0;
        while (i < s.size()) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            uint32_t cp = 0;
            if (c < 0x80) { cp = c; i += 1; }
            else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
                cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F); i += 2;
            }
            else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
                cp = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F); i += 3;
            }
            else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
                cp = ((c & 0x07) << 18) | ((s[i + 1] & 0x3F) << 12) | ((s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F); i += 4;
            }
            else { i += 1; continue; }
            out.push_back(cp);
        }
        return out;
    }

    inline std::string codepointsToUtf8(const std::vector<uint32_t>& cps) {
        std::string out;
        for (uint32_t cp : cps) {
            if (cp < 0x80) out.push_back(static_cast<char>(cp));
            else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else {
                out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }
        return out;
    }

    inline std::string shapeLine(const std::vector<uint32_t>& line) {
        bool hasArabic = false;
        std::vector<uint32_t> clean;
        for (uint32_t cp : line) {
            if (isDiacritic(cp)) continue;
            if (cp >= 0x0600 && cp <= 0x06FF) hasArabic = true;
            clean.push_back(cp);
        }
        if (!hasArabic) return codepointsToUtf8(line);

        const auto& forms = getForms();
        std::vector<uint32_t> shaped;
        for (size_t i = 0; i < clean.size(); ++i) {
            uint32_t cur = clean[i];
            bool prevJoins = (i > 0) && joinsNext(clean[i - 1]);

            // Handle Lam-Alef ligatures
            if (cur == 0x0644 && i + 1 < clean.size()) {
                uint32_t nxt = clean[i + 1];
                uint32_t lig = 0;
                if (nxt == 0x0622) lig = prevJoins ? 0xFEF6 : 0xFEF5;
                else if (nxt == 0x0623) lig = prevJoins ? 0xFEF8 : 0xFEF7;
                else if (nxt == 0x0625) lig = prevJoins ? 0xFEFA : 0xFEF9;
                else if (nxt == 0x0627) lig = prevJoins ? 0xFEFC : 0xFEFB;
                if (lig != 0) {
                    shaped.push_back(lig);
                    ++i;
                    continue;
                }
            }

            auto it = forms.find(cur);
            if (it == forms.end()) {
                shaped.push_back(cur);
                continue;
            }
            bool nextExists = (i + 1 < clean.size()) && isArabicLetter(clean[i + 1]);
            bool canJoinNext = nextExists && (it->second.ini != 0);

            if (prevJoins && canJoinNext)      shaped.push_back(it->second.med);
            else if (prevJoins)                shaped.push_back(it->second.fin);
            else if (canJoinNext)              shaped.push_back(it->second.ini);
            else                               shaped.push_back(it->second.iso);
        }

        // Visual RTL reverse while preserving embedded Latin words and numbers
        std::reverse(shaped.begin(), shaped.end());
        size_t i = 0;
        while (i < shaped.size()) {
            auto isLtr = [](uint32_t c) {
                return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                    (c >= 'a' && c <= 'z') || c == '_' || c == '.' || c == '%';
                };
            if (isLtr(shaped[i])) {
                size_t j = i;
                while (j < shaped.size() && isLtr(shaped[j])) ++j;
                std::reverse(shaped.begin() + i, shaped.begin() + j);
                i = j;
            }
            else {
                ++i;
            }
        }
        return codepointsToUtf8(shaped);
    }

    // Wraps text into visual lines and shapes each line for ImGui rendering
    inline std::vector<std::string> formatForImGui(const std::string& utf8, size_t maxCharsPerLine = 42) {
        auto cps = utf8ToCodepoints(utf8);
        std::vector<std::string> lines;
        std::vector<uint32_t> current;
        std::vector<uint32_t> word;

        auto flushWord = [&]() {
            if (word.empty()) return;
            if (!current.empty() && current.size() + 1 + word.size() > maxCharsPerLine) {
                lines.push_back(shapeLine(current));
                current.clear();
            }
            if (!current.empty()) current.push_back(' ');
            current.insert(current.end(), word.begin(), word.end());
            word.clear();
            };

        for (uint32_t cp : cps) {
            if (cp == '\n') {
                flushWord();
                lines.push_back(shapeLine(current));
                current.clear();
            }
            else if (cp == ' ') {
                flushWord();
            }
            else {
                word.push_back(cp);
            }
        }
        flushWord();
        if (!current.empty()) lines.push_back(shapeLine(current));
        return lines;
    }

} // namespace ArabicText