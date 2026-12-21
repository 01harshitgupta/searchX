#pragma once

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace searchx {

/**
 * Text Processing Pipeline: Tokenization, Stop-Word Removal & Porter Stemmer.
 *
 * Why do search engines stem and strip stop words?
 *   1. Stop words ("the", "is", "of", "and") appear in almost every document.
 *      Removing them shrinks the inverted index by ~30-40% and cuts noise.
 *   2. Stemming collapses morphological variants ("running", "runs" -> "run";
 *      "thoughts" -> "thought") so a user searching "thinking" or "think"
 *      matches relevant pages even when exact wording differs.
 *
 * Note: Autocomplete & spell-correction should use `tokenize_raw()` (unstemmed)
 * so users see real English words ("einstein", "thoughts") instead of stems.
 */
class Tokenizer {
public:
    /** Returns true if `word` (already lowercased) is a common English stop word. */
    [[nodiscard]] static bool is_stop_word(std::string_view word) {
        static const std::unordered_set<std::string_view> kStopWords = {
            "a", "about", "above", "after", "again", "against", "all", "am", "an",
            "and", "any", "are", "aren", "as", "at", "be", "because", "been", "before",
            "being", "below", "between", "both", "but", "by", "can", "cannot", "could",
            "did", "do", "does", "doing", "down", "during", "each", "few", "for", "from",
            "further", "had", "has", "have", "having", "he", "her", "here", "hers",
            "herself", "him", "himself", "his", "how", "i", "if", "in", "into", "is",
            "it", "its", "itself", "just", "me", "more", "most", "my", "myself", "no",
            "nor", "not", "now", "of", "off", "on", "once", "only", "or", "other", "our",
            "ours", "ourselves", "out", "over", "own", "s", "same", "she", "should", "so",
            "some", "such", "t", "than", "that", "the", "their", "theirs", "them",
            "themselves", "then", "there", "these", "they", "this", "those", "through",
            "to", "too", "under", "until", "up", "very", "was", "we", "were", "what",
            "when", "where", "which", "while", "who", "whom", "why", "will", "with",
            "would", "you", "your", "yours", "yourself", "yourselves"
        };
        return kStopWords.find(word) != kStopWords.end();
    }

    /**
     * Lowercases and splits `text` into alphanumeric tokens (unstemmed).
     * Filters single-character non-numeric tokens to keep vocab clean.
     */
    [[nodiscard]] static std::vector<std::string> tokenize_raw(std::string_view text,
                                                               bool drop_stop_words = true) {
        std::vector<std::string> tokens;
        std::string current;
        auto flush = [&]() {
            if (!current.empty()) {
                const bool is_num = std::isdigit(static_cast<unsigned char>(current.front())) != 0;
                if ((current.size() >= 2 || is_num) &&
                    (!drop_stop_words || !is_stop_word(current))) {
                    tokens.push_back(std::move(current));
                }
                current.clear();
            }
        };

        for (unsigned char c : text) {
            if (std::isalnum(c)) {
                current.push_back(static_cast<char>(std::tolower(c)));
            } else {
                flush();
            }
        }
        flush();
        return tokens;
    }

    /** Full indexing/querying pipeline: lowercase -> drop stop words -> Porter stem. */
    [[nodiscard]] static std::vector<std::string> tokenize_and_stem(std::string_view text) {
        std::vector<std::string> raw = tokenize_raw(text, /*drop_stop_words=*/true);
        for (auto& tok : raw) {
            tok = stem_porter(tok);
        }
        return raw;
    }

    /**
     * Compact, faithful implementation of Martin Porter's 1980 English Stemmer.
     *
     * Rules are grouped into 5 sequential steps based on the consonant-vowel
     * measure `m` of a stem: `[C](VC)^m[V]`.
     *   Step 1a: Plurals ("caresses"->"caress", "cats"->"cat", "ties"->"ti")
     *   Step 1b: Past/progressive ("agreed"->"agree", "plastered"->"plaster", "running"->"run")
     *   Step 1c: Terminal y->i when stem contains a vowel ("happy"->"happi")
     *   Step 2:  Common derivational suffixes ("relational"->"relat", "ization"->"ize")
     *   Step 3:  Additional derivational suffixes ("icate"->"ic", "ful"->"", "ness"->"")
     *   Step 4:  Residual suffixes when m > 1 ("al", "ance", "ement", "ion", "ment", ...)
     *   Step 5:  Tidy trailing 'e' and double 'l'
     */
    [[nodiscard]] static std::string stem_porter(std::string_view input) {
        if (input.size() <= 2) return std::string(input);
        std::string w(input);

        // Step 1a
        if (ends_with(w, "sses")) replace_suffix(w, 4, "ss");
        else if (ends_with(w, "ies")) replace_suffix(w, 3, "i");
        else if (!ends_with(w, "ss") && ends_with(w, "s")) w.pop_back();

        // Step 1b
        bool step1b_extra = false;
        if (ends_with(w, "eed")) {
            if (measure(w, w.size() - 3) > 0) w.pop_back();
        } else if (ends_with(w, "ed") && contains_vowel(w, w.size() - 2)) {
            w.resize(w.size() - 2);
            step1b_extra = true;
        } else if (ends_with(w, "ing") && contains_vowel(w, w.size() - 3)) {
            w.resize(w.size() - 3);
            step1b_extra = true;
        }

        if (step1b_extra && !w.empty()) {
            if (ends_with(w, "at") || ends_with(w, "bl") || ends_with(w, "iz")) {
                w.push_back('e');
            } else if (ends_double_consonant(w) &&
                       w.back() != 'l' && w.back() != 's' && w.back() != 'z') {
                w.pop_back();
            } else if (measure(w, w.size()) == 1 && ends_cvc(w, w.size())) {
                w.push_back('e');
            }
        }

        // Step 1c
        if (ends_with(w, "y") && w.size() > 1 && contains_vowel(w, w.size() - 1)) {
            w.back() = 'i';
        }

        // Step 2
        static constexpr std::pair<std::string_view, std::string_view> kStep2[] = {
            {"ational", "ate"}, {"tional", "tion"}, {"enci", "ence"}, {"anci", "ance"},
            {"izer", "ize"}, {"bli", "ble"}, {"alli", "al"}, {"entli", "ent"},
            {"eli", "e"}, {"ousli", "ous"}, {"ization", "ize"}, {"ation", "ate"},
            {"ator", "ate"}, {"alism", "al"}, {"iveness", "ive"}, {"fulness", "ful"},
            {"ousness", "ous"}, {"aliti", "al"}, {"iviti", "ive"}, {"biliti", "ble"},
            {"logi", "log"}
        };
        for (const auto& [suf, rep] : kStep2) {
            if (ends_with(w, suf)) {
                const std::size_t stem_len = w.size() - suf.size();
                if (measure(w, stem_len) > 0) replace_suffix(w, suf.size(), rep);
                break;
            }
        }

        // Step 3
        static constexpr std::pair<std::string_view, std::string_view> kStep3[] = {
            {"icate", "ic"}, {"ative", ""}, {"alize", "al"},
            {"iciti", "ic"}, {"ical", "ic"}, {"ful", ""}, {"ness", ""}
        };
        for (const auto& [suf, rep] : kStep3) {
            if (ends_with(w, suf)) {
                const std::size_t stem_len = w.size() - suf.size();
                if (measure(w, stem_len) > 0) replace_suffix(w, suf.size(), rep);
                break;
            }
        }

        // Step 4
        static constexpr std::string_view kStep4[] = {
            "al", "ance", "ence", "er", "ic", "able", "ible", "ant", "ement",
            "ment", "ent", "ion", "ou", "ism", "ate", "iti", "ous", "ive", "ize"
        };
        for (const auto& suf : kStep4) {
            if (ends_with(w, suf)) {
                const std::size_t stem_len = w.size() - suf.size();
                if (suf == "ion") {
                    if (stem_len > 0 && (w[stem_len - 1] == 's' || w[stem_len - 1] == 't') &&
                        measure(w, stem_len) > 1) {
                        w.resize(stem_len);
                    }
                } else if (measure(w, stem_len) > 1) {
                    w.resize(stem_len);
                }
                break;
            }
        }

        // Step 5a
        if (ends_with(w, "e")) {
            const std::size_t stem_len = w.size() - 1;
            const int m = measure(w, stem_len);
            if (m > 1 || (m == 1 && !ends_cvc(w, stem_len))) {
                w.pop_back();
            }
        }

        // Step 5b
        if (w.size() > 1 && measure(w, w.size()) > 1 &&
            ends_double_consonant(w) && w.back() == 'l') {
            w.pop_back();
        }

        return w;
    }

private:
    static bool ends_with(std::string_view s, std::string_view suffix) {
        return s.size() >= suffix.size() &&
               s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    static void replace_suffix(std::string& s, std::size_t suf_len, std::string_view rep) {
        s.resize(s.size() - suf_len);
        s.append(rep);
    }

    static bool is_consonant(std::string_view w, std::size_t idx) {
        const char c = w[idx];
        if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') return false;
        if (c == 'y') return (idx == 0) ? true : !is_consonant(w, idx - 1);
        return true;
    }

    static int measure(std::string_view w, std::size_t len) {
        int m = 0;
        std::size_t i = 0;
        while (i < len && is_consonant(w, i)) ++i; // skip leading C
        while (i < len) {
            while (i < len && !is_consonant(w, i)) ++i; // V+
            if (i >= len) break;
            ++m;
            while (i < len && is_consonant(w, i)) ++i;  // C+
        }
        return m;
    }

    static bool contains_vowel(std::string_view w, std::size_t len) {
        for (std::size_t i = 0; i < len; ++i) {
            if (!is_consonant(w, i)) return true;
        }
        return false;
    }

    static bool ends_double_consonant(std::string_view w) {
        return w.size() >= 2 &&
               w[w.size() - 1] == w[w.size() - 2] &&
               is_consonant(w, w.size() - 1);
    }

    static bool ends_cvc(std::string_view w, std::size_t len) {
        if (len < 3) return false;
        const char last = w[len - 1];
        if (last == 'w' || last == 'x' || last == 'y') return false;
        return is_consonant(w, len - 3) &&
               !is_consonant(w, len - 2) &&
               is_consonant(w, len - 1);
    }
};

} // namespace searchx
