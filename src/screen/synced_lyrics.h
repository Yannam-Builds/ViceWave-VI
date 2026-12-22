#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace lyrics {

struct Word { double time; size_t at; };   // at: where it starts in the line's text, in bytes
struct Line {
    double time;
    std::string text;
    std::vector<Word> words;               // only from files that time every word ("Enhanced LRC")
};

// "<00:12.00>First <00:12.60>line": takes the stamps out of the text. One at the very end says when the last word ends.
inline std::vector<Word> takeWords(std::string& text) {
    std::vector<Word> words;
    if (text.find('<') == std::string::npos) return words;
    std::string out;
    for (size_t i = 0; i < text.size();) {
        int minute = 0, used = 0;
        double second = 0;
        if (text[i] == '<' && i + 1 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '9' &&
            sscanf(text.c_str() + i, "<%4d:%8lf>%n", &minute, &second, &used) == 2 && used > 0 && second >= 0 && second < 60) {
            const double time = minute * 60 + second;
            if (words.empty() || time >= words.back().time) words.push_back({time, out.size()});
            i += static_cast<size_t>(used);
            continue;
        }
        if (text[i] == ' ' && (out.empty() || out.back() == ' ')) { ++i; continue; }   // the gaps the stamps leave
        out += text[i++];
    }
    if (words.empty()) return words;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    for (auto& w : words) {
        while (w.at < out.size() && out[w.at] == ' ') ++w.at;
        w.at = std::min(w.at, out.size());
    }
    text = std::move(out);
    return words;
}

inline std::vector<Line> parse(std::string contents) {
    if (contents.compare(0, 3, "\xef\xbb\xbf") == 0) contents.erase(0, 3);

    std::vector<Line> lyrics;
    for (size_t start = 0; start < contents.size();) {
        const auto newline = contents.find('\n', start);
        const size_t end = newline == std::string::npos ? contents.size() : newline;
        std::string line = contents.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<double> times;
        size_t text = 0;
        while (text < line.size() && line[text] == '[') {
            const size_t close = line.find(']', text + 1);
            if (close == std::string::npos) break;
            const size_t colon = line.find(':', text + 1);
            if (colon == std::string::npos || colon >= close || colon - text < 2 || colon - text > 4) break;
            if (line.find_first_not_of("0123456789", text + 1) != colon) break;
            const size_t tail = line.find_first_not_of("0123456789.", colon + 1);
            if (tail != close || close - colon < 3 || close - colon > 7) break;
            const int minute = atoi(line.c_str() + text + 1);
            char* parsed = nullptr;
            const double seconds = strtod(line.c_str() + colon + 1, &parsed);
            if (parsed != line.c_str() + close || seconds >= 60) break;
            times.push_back(minute * 60 + seconds);
            text = close + 1;
        }
        if (times.empty()) continue;
        std::string sung = line.substr(text);
        const auto words = takeWords(sung);
        for (double time : times) {        // a line sung again has its words that much later
            lyrics.push_back({time, sung, words});
            for (auto& w : lyrics.back().words) w.time += time - times.front();
        }
    }
    std::stable_sort(lyrics.begin(), lyrics.end(), [](const Line& a, const Line& b) { return a.time < b.time; });
    return lyrics;
}

// Language preference: 0 = Original (matches title / avoids fan translations), 1 = English, 2 = Español, 3 = Any
void setLanguage(int lang);
// words: look for lyrics that time every word first (Karalyr), then the usual ones (LRCLIB).
void request(const std::wstring& dataDir, const std::string& title, const std::string& artist,
    const std::string& album, int duration, bool words = false);
std::string lineAt(double seconds);
// Every line of the last lookup (none while it runs or when nothing was found), if they changed since `seen` (0: never read).
bool changedSince(unsigned& seen, std::vector<Line>& out);
std::string status();   // how the last lookup went, for the log
void clear();
void stop();

}  // namespace lyrics
