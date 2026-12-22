#pragma once
#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace lyrics {

struct Line {
    double time;
    std::string text;
};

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
        for (double time : times) lyrics.push_back({time, line.substr(text)});
    }
    std::stable_sort(lyrics.begin(), lyrics.end(), [](const Line& a, const Line& b) { return a.time < b.time; });
    return lyrics;
}

// Language preference: 0 = Original (matches title / avoids fan translations), 1 = English, 2 = Español, 3 = Any
void setLanguage(int lang);
void request(const std::wstring& dataDir, const std::string& title, const std::string& artist,
    const std::string& album, int duration);
std::string lineAt(double seconds);
std::vector<Line> all();    // every line of the last lookup (empty while it runs or when nothing was found)
std::string status();   // how the last lookup went, for the log
void clear();
void stop();

}  // namespace lyrics
