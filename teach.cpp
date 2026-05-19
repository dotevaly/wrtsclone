#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <algorithm>
#include <map>
#include <random>
#include <chrono>
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <signal.h>
#include <cctype>

using namespace std;

const string PNK = "\033[38;5;200m";
const string PPL = "\033[38;5;141m";
const string WHT = "\033[38;5;255m";
const string RED = "\033[38;5;196m";
const string BLD = "\033[1m";
const string RST = "\033[0m";
const string REV = "\033[7m";

struct Card {
    string word;
    string def;
};

struct Stats {
    int correct = 0;
    int wrong_count = 0;
    int skipped = 0;
    int streak = 0;
    int best = 0;
    vector<Card> wrong;
    map<string,int> level;
};

// -------- terminal --------

struct termios orig_tio;

void restore_mode() {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_tio);
}

void cleanup(int) {
    restore_mode();
    exit(0);
}

void raw_mode() {
    tcgetattr(STDIN_FILENO, &orig_tio);
    termios raw = orig_tio;
    raw.c_lflag &= ~(ECHO | ICANON);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    signal(SIGINT, cleanup);
    signal(SIGTERM, cleanup);
    atexit(restore_mode);
}

int cols() {
    winsize w = {};
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);
    return w.ws_col ? w.ws_col : 80;
}

int rows() {
    winsize w = {};
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);
    return w.ws_row ? w.ws_row : 24;
}

char getch() {
    char c;
    if (read(STDIN_FILENO, &c, 1) != 1) return 0;
    if (c == '\033') {
        char s[2];
        if (read(STDIN_FILENO, s, 1) == 1 && s[0] == '[')
            read(STDIN_FILENO, s, 1);
        return 0;
    }
    return c;
}

char getraw() {
    char c = 0;
    if (read(STDIN_FILENO, &c, 1) != 1) return 0;
    return c;
}

// -------- load --------

vector<Card> load_cards(const string& path) {
    vector<Card> cards;
    ifstream f(path);
    if (!f.is_open()) {
        cerr << "error: cannot open '" << path << "'\n";
        exit(1);
    }
    string line;
    while (getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto p = line.find('=');
        if (p == string::npos) continue;
        string w = line.substr(0, p);
        string d = line.substr(p + 1);
        auto trim = [](string& s) {
            auto a = s.find_first_not_of(" \t\r\n");
            auto b = s.find_last_not_of(" \t\r\n");
            if (a == string::npos) s.clear();
            else s = s.substr(a, b - a + 1);
        };
        trim(w); trim(d);
        if (!w.empty() && !d.empty())
            cards.push_back({w, d});
    }
    if (cards.empty()) {
        cerr << "error: no valid word = definition pairs in '" << path << "'\n";
        exit(1);
    }
    return cards;
}

// -------- normalize --------

string normalize(const string& s) {
    string out;
    for (char c : s) {
        if (isalnum(c) || c == ' ' || c == '-')
            out += tolower(c);
    }
    size_t a = out.find_first_not_of(' ');
    size_t b = out.find_last_not_of(' ');
    if (a == string::npos) return "";
    string trimmed = out.substr(a, b - a + 1);
    string result;
    bool prev_space = false;
    for (char c : trimmed) {
        if (c == ' ') {
            if (!prev_space) result += ' ';
            prev_space = true;
        } else {
            result += c;
            prev_space = false;
        }
    }
    return result;
}

// -------- fuzzy match --------

bool is_partial_match(const string& a, const string& b) {
    if (a.empty() || b.empty()) return false;
    int m = a.size(), n = b.size();

    // one contains the other
    if (a.find(b) != string::npos || b.find(a) != string::npos) return true;

    // long common prefix (>= 3 chars and at least half the shorter word)
    int prefix = 0;
    while (prefix < min(m, n) && a[prefix] == b[prefix]) prefix++;
    if (prefix >= max(3, min(m, n) / 2)) return true;

    // Levenshtein distance <= 2
    if (abs(m - n) > 2) return false;
    vector<int> prev(n + 1), cur(n + 1);
    for (int j = 0; j <= n; j++) prev[j] = j;
    for (int i = 1; i <= m; i++) {
        cur[0] = i;
        for (int j = 1; j <= n; j++)
            cur[j] = min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        swap(prev, cur);
    }
    return prev[n] <= 2;
}

// -------- wrap --------

vector<string> wrap(const string& s, int w) {
    vector<string> out;
    int i = 0, n = s.size();
    while (i < n) {
        if (s[i] == '\n') { out.emplace_back(); i++; continue; }
        int j = i;
        while (j < n && s[j] != ' ' && s[j] != '\n') j++;
        string word = s.substr(i, j - i);
        char delim = (j < n) ? s[j] : 0;
        if (out.empty() || (!out.back().empty() && (int)out.back().size() + 1 + (int)word.size() > w)) {
            if (word.size() > (size_t)w && !out.empty())
                out.emplace_back();
            out.push_back(word);
        } else if (out.back().empty()) {
            out.back() = word;
        } else {
            out.back() += ' ';
            out.back() += word;
        }
        if (delim == '\n') out.emplace_back();
        i = j + 1;
    }
    if (out.empty()) out.emplace_back();
    return out;
}

// -------- draw helpers --------

void say(int y, int x, const string& text) {
    cout << "\033[" << y << ";" << x << "H" << text << RST << flush;
}

void say_styled(int y, int x, const string& text, const string& style) {
    cout << "\033[" << y << ";" << x << "H" << style << text << RST << flush;
}

// -------- top bar (full-width progress) --------

void draw_topbar(int idx, int total, const Stats& st, int total_cards, const string& label = "") {
    int w = cols();
    int bar_w = w - 8;
    if (bar_w < 4) bar_w = 4;

    string pb;
    if (!st.level.empty()) {
        int pink = 0, purple = 0, red = 0;
        for (auto& kv : st.level) {
            if (kv.second >= 3) pink++;
            else if (kv.second == 2) purple++;
            else if (kv.second == 1) red++;
        }
        int white = total_cards - pink - purple - red;
        int px_pink = total_cards > 0 ? pink * bar_w / total_cards : 0;
        int px_purple = total_cards > 0 ? purple * bar_w / total_cards : 0;
        int px_red = total_cards > 0 ? red * bar_w / total_cards : 0;
        int px_white = bar_w - px_pink - px_purple - px_red;
        pb = PNK;
        for (int i = 0; i < px_pink; i++) pb += '#';
        pb += PPL;
        for (int i = 0; i < px_purple; i++) pb += '#';
        pb += RED;
        for (int i = 0; i < px_red; i++) pb += '#';
        pb += WHT;
        for (int i = 0; i < px_white; i++) pb += '-';
        pb += RST;
    } else {
        int rem = max(0, total_cards - st.correct - st.wrong_count);
        int cseg = total_cards > 0 ? st.correct * bar_w / total_cards : 0;
        int wseg = total_cards > 0 ? st.wrong_count * bar_w / total_cards : 0;
        int rseg = bar_w - cseg - wseg;
        pb = PNK;
        for (int i = 0; i < cseg; i++) pb += '#';
        pb += PPL;
        for (int i = 0; i < wseg; i++) pb += '#';
        pb += WHT;
        for (int i = 0; i < rseg; i++) pb += '-';
        pb += RST;
    }

    string label_text = label.empty() ? "" : "  " + label;
    say(1, 1, pb + "  " + to_string(idx + 1) + "/" + to_string(total) + label_text);

    cout << "\033[2;1H" << PNK;
    for (int i = 1; i <= w; i++) cout << "\u2500";
    cout << RST << flush;
}

// -------- right-side stats --------

// -------- box helper --------

void draw_box_top(int y, int x, int w) {
    cout << "\033[" << y << ";" << x << "H" << PNK << "\u250c";
    for (int i = x + 1; i < x + w - 1; i++) cout << "\u2500";
    cout << "\u2510" << RST << flush;
}

void draw_box_bottom(int y, int x, int w) {
    cout << "\033[" << y << ";" << x << "H" << PNK << "\u2514";
    for (int i = x + 1; i < x + w - 1; i++) cout << "\u2500";
    cout << "\u2518" << RST << flush;
}

void draw_box_line(int y, int x, int w, const string& text, const string& style = "") {
    int tlen = (int)text.size();
    int fill = max(0, w - 2 - tlen);
    cout << "\033[" << y << ";" << x << "H" << PNK << "\u2502" << RST
         << style << text << RST << string(fill, ' ') << PNK << "\u2502" << RST << flush;
}

// -------- right-side stats --------

void draw_stats(const Stats& st, int total_cards, int total_deck = 0) {
    int w = cols();
    int h = rows();
    int sx = w - 20;
    if (sx < 1) sx = 1;
    int bx = sx - 1;
    int cy = max(4, h - 4);

    for (int y = 2; y < cy; y++)
        cout << "\033[" << y << ";" << bx << "H" << PPL << "\u2502" << RST << flush;

    if (!st.level.empty() && total_deck > 0) {
        int completed = 0;
        for (auto& kv : st.level)
            if (kv.second >= 3) completed++;
        int rem = total_deck - completed;
        say_styled(3, sx, "Completed", PNK);
        say(4, sx, "  " + to_string(completed));
        say_styled(6, sx, "Attempts", WHT);
        say(7, sx, "  " + to_string(st.correct));
        say_styled(9, sx, "Wrong", PPL);
        say(10, sx, "  " + to_string(st.wrong_count));
        say_styled(12, sx, "Left", WHT);
        say(13, sx, "  " + to_string(rem));
    } else {
        int rem = max(0, total_cards - st.correct - st.wrong_count);
        say_styled(3, sx, "Correct", PNK);
        say(4, sx, "  " + to_string(st.correct));
        say_styled(6, sx, "Wrong", PPL);
        say(7, sx, "  " + to_string(st.wrong_count));
        say_styled(9, sx, "Left", WHT);
        say(10, sx, "  " + to_string(rem));
        say_styled(12, sx, "Done", WHT);
        say(13, sx, "  " + to_string(st.correct + st.wrong_count) + "/" + to_string(total_cards));
    }

}

// -------- chatbox --------

void draw_chatbox(const string& input, const string& feedback) {
    int cy = max(4, rows() - 4);
    int w = cols();

    string content = feedback.empty() ? ("Answer: " + input) : feedback;

    cout << "\033[" << cy << ";1H" << PNK << "\u250c";
    for (int i = 2; i < w; i++) cout << "\u2500";
    cout << "\u2510" << RST;

    cout << "\033[" << (cy + 1) << ";1H" << PNK << "\u2502" << RST << "  " << content;
    int used = 4 + (int)content.size();
    for (int i = used + 1; i < w - 1; i++) cout << ' ';
    cout << PNK << "\u2502" << RST << flush;

    cout << "\033[" << (cy + 2) << ";1H" << PNK << "\u2514";
    for (int i = 2; i < w; i++) cout << "\u2500";
    cout << "\u2518" << RST << flush;
}

void update_chatbox_input(const string& input) {
    int cy = max(4, rows() - 3);
    cout << "\033[" << cy << ";12H" << input << " \033[D" << flush;
}

void draw_bottom_box(const vector<string>& lines) {
    int w = cols();
    int h = rows();
    int n = (int)lines.size();
    int needed = n + 2;
    int cy = max(4, h - needed - 1);
    if (cy + needed > h) cy = h - needed;
    if (cy < 2) cy = 2;

    cout << "\033[" << cy << ";1H" << PNK << "\u250c";
    for (int i = 2; i < w; i++) cout << "\u2500";
    cout << "\u2510" << RST;

    for (int li = 0; li < n; li++) {
        int y = cy + 1 + li;
        if (y > h - 1) break;
        cout << "\033[" << y << ";1H" << PNK << "\u2502" << RST << "  " << lines[li];
        int used = 4 + (int)lines[li].size();
        for (int i = used + 1; i < w - 1; i++) cout << ' ';
        cout << PNK << "\u2502" << RST << flush;
    }

    int by = cy + 1 + n;
    if (by <= h) {
        cout << "\033[" << by << ";1H" << PNK << "\u2514";
        for (int i = 2; i < w; i++) cout << "\u2500";
        cout << "\u2518" << RST << flush;
    }
}

void update_chatbox_feedback(const string& feedback, const string& input) {
    int cy = max(4, rows() - 3);
    int w = cols();
    string content = feedback.empty() ? ("Answer: " + input) : feedback;
    cout << "\033[" << cy << ";1H" << PNK << "\u2502" << RST << "  " << content;
    int used = 4 + (int)content.size();
    for (int i = used + 1; i < w - 1; i++) cout << ' ';
    cout << PNK << "\u2502" << RST << flush;
}

// -------- card screen --------

void draw_card(const Card& card, int idx, int total, const Stats& st, int total_cards,
               int& out_def_n) {
    cout << "\033[2J\033[H" << flush;
    draw_topbar(idx, total, st, total_cards);
    draw_stats(st, total_cards);

    int w = cols();
    int h = rows();
    int cy = max(4, h - 4);
    int sx = max(w - 20, 1);
    int bx = sx - 1;

    int box_w = min(bx - 8, 72);
    if (box_w < 20) box_w = 20;
    int box_x = max(2, (bx - box_w) / 2);

    auto lines = wrap(card.def, box_w - 4);
    out_def_n = lines.size();

    int box_h = out_def_n + 3;
    int avail_h = cy - 2;
    int box_y = max(2, 2 + (avail_h - box_h) / 3);

    draw_box_top(box_y, box_x, box_w);
    draw_box_line(box_y + 1, box_x, box_w, "  > Definition:", PNK + BLD);
    for (int i = 0; i < out_def_n; i++) {
        int ly = box_y + 2 + i;
        if (ly >= cy) break;
        draw_box_line(ly, box_x, box_w, "  " + lines[i], BLD);
    }
    draw_box_bottom(box_y + 2 + out_def_n, box_x, box_w);
}

// -------- bottom bar --------

void update_bottom_bar(const string& text) {
    int w = cols();
    int h = rows();
    cout << "\033[" << (h - 1) << ";1H" << REV << "  " << text;
    cout << "\033[" << (h - 1) << ";" << (w - 1) << "H  " << RST << flush;
}

// -------- summary --------

void show_summary(const Stats& st, int total, int total_deck = 0) {
    cout << "\033[2J\033[H" << flush;
    int w = cols();
    int h = rows();

    int display_total = (!st.level.empty() && total_deck > 0) ? total_deck : total;
    int display_correct = 0;
    int display_wrong = 0;
    string pb;
    if (!st.level.empty() && total_deck > 0) {
        int pink = 0, purple = 0, red = 0;
        for (auto& kv : st.level) {
            if (kv.second >= 3) pink++;
            else if (kv.second == 2) purple++;
            else if (kv.second == 1) red++;
        }
        int white = total_deck - pink - purple - red;
        int bar_w = w - 8;
        if (bar_w < 4) bar_w = 4;
        int px_pink = total_deck > 0 ? pink * bar_w / total_deck : 0;
        int px_purple = total_deck > 0 ? purple * bar_w / total_deck : 0;
        int px_red = total_deck > 0 ? red * bar_w / total_deck : 0;
        int px_white = bar_w - px_pink - px_purple - px_red;
        pb = PNK;
        for (int i = 0; i < px_pink; i++) pb += '#';
        pb += PPL;
        for (int i = 0; i < px_purple; i++) pb += '#';
        pb += RED;
        for (int i = 0; i < px_red; i++) pb += '#';
        pb += WHT;
        for (int i = 0; i < px_white; i++) pb += '-';
        pb += RST;
        display_correct = pink;
        display_wrong = red;
    } else {
        int bar_w = w - 8;
        if (bar_w < 4) bar_w = 4;
        int cseg = total > 0 ? st.correct * bar_w / total : 0;
        int wseg = total > 0 ? st.wrong_count * bar_w / total : 0;
        int rseg = bar_w - cseg - wseg;
        pb = PNK;
        for (int i = 0; i < cseg; i++) pb += '#';
        pb += PPL;
        for (int i = 0; i < wseg; i++) pb += '#';
        pb += WHT;
        for (int i = 0; i < rseg; i++) pb += '-';
        pb += RST;
        display_correct = st.correct;
        display_wrong = st.wrong_count;
    }
    int pct = display_total > 0 ? display_correct * 100 / display_total : 0;
    say(1, 1, pb + "  " + to_string(display_correct) + "/" + to_string(display_total));

    cout << "\033[2;1H" << PNK;
    for (int i = 1; i <= w; i++) cout << "\u2500";
    cout << RST << flush;

    int box_w = min(46, w - 8);
    int box_x = (w - box_w) / 2;
    int box_y = 4;

    draw_box_top(box_y, box_x, box_w);

    int ly = box_y + 1;
    string title = "  Session Complete";
    int pad = (box_w - 2 - (int)title.size()) / 2;
    draw_box_line(ly, box_x, box_w, string(pad, ' ') + title, BLD);

    ly = box_y + 2;
    draw_box_line(ly, box_x, box_w, "", "");

    ly = box_y + 3;
    draw_box_line(ly, box_x, box_w, "  v  " + to_string(display_correct) + " / " + to_string(display_total)
                  + "  (" + to_string(pct) + "%)", PNK + BLD);

    ly = box_y + 4;
    if (st.wrong_count > 0)
        draw_box_line(ly, box_x, box_w, "  x  " + to_string(st.wrong_count) + " wrong",
                      PPL + BLD);
    else
        draw_box_line(ly, box_x, box_w, "  x  0 wrong", PPL + BLD);

    ly = box_y + 5;
    if (st.skipped > 0)
        draw_box_line(ly, box_x, box_w, "  ~  " + to_string(st.skipped) + " skipped", WHT + BLD);
    else
        draw_box_line(ly, box_x, box_w, "  ~  0 skipped", WHT + BLD);

    ly = box_y + 6;
    draw_box_line(ly, box_x, box_w, "  best streak:  " + to_string(st.best), WHT);

    ly = box_y + 7;
    draw_box_line(ly, box_x, box_w, "", "");

    draw_box_bottom(box_y + 8, box_x, box_w);

    int wy = box_y + 10;
    if (!st.wrong.empty()) {
        say_styled(wy, 4, "Wrong words:", BLD);
        wy++;
        for (auto& c : st.wrong) {
            if (wy >= h - 4) break;
            string line = c.word + "  =  " + c.def;
            if ((int)line.size() > w - 12)
                line = line.substr(0, w - 15) + "...";
            say(wy, 6, line);
            wy++;
        }
    }

    cout << "\033[" << (h - 1) << ";1H" << REV;
    if (st.wrong.empty())
        cout << "  [SPACE] play again  [Q] quit  ";
    else
        cout << "  [R] retry wrong  [SPACE] play again  [Q] quit  ";
    cout << "\033[" << (h - 1) << ";" << (w - 1) << "H  " << RST << flush;
}

// -------- game round --------

int play_round(vector<Card>& cards) {
    Stats st;
    unsigned seed = chrono::system_clock::now().time_since_epoch().count();
    default_random_engine rng(seed);

    int total_cards = cards.size();
    vector<Card> deck = cards;
    shuffle(deck.begin(), deck.end(), rng);

    int def_n;

    while (!deck.empty()) {
        vector<Card> next_pass;
        for (int idx = 0; idx < (int)deck.size(); idx++) {
            Card& card = deck[idx];

            draw_card(card, idx, deck.size(), st, total_cards, def_n);
            draw_chatbox("", "");

            string input;
            while (true) {
                update_chatbox_input(input);
                char key = getraw();
                if (key == '\x11') return -1;

                if (key == '\n' || key == '\r') {
                    if (input.empty()) {
                        st.skipped++;
                        next_pass.push_back(card);
                        update_chatbox_feedback(PNK + "~ " + card.word + RST, "");
                        draw_stats(st, total_cards);
                        update_bottom_bar("  [SPACE] next  [Q] quit  ");
                        while (true) {
                            char k = getch();
                            if (k == ' ' || k == '\n') break;
                            if (k == 'q' || k == 'Q' || k == '\x11') return -1;
                        }
                        break;
                    }

                    string norm_input = normalize(input);
                    string norm_answer = normalize(card.word);

                    if (norm_input == norm_answer) {
                        st.correct++;
                        st.streak++;
                        if (st.streak > st.best) st.best = st.streak;
                        update_chatbox_feedback(PNK + "v Correct!" + RST, input);
                    } else if (is_partial_match(norm_input, norm_answer)) {
                        string prompt = "~ \"" + input + "\" -> \"" + card.word + "\"?  [Y/N]";
                        update_chatbox_feedback(prompt, input);
                        draw_stats(st, total_cards);
                        draw_topbar(idx, deck.size(), st, total_cards);
                        update_bottom_bar("  [Y] correct  [N] wrong  ");
                        while (true) {
                            char k = getch();
                            if (k == 'y' || k == 'Y') {
                                st.correct++;
                                st.streak++;
                                if (st.streak > st.best) st.best = st.streak;
                                update_chatbox_feedback(PNK + "v Correct!" + RST, input);
                                break;
                            }
                            if (k == 'n' || k == 'N') {
                                st.streak = 0;
                                st.wrong_count++;
                                st.wrong.push_back(card);
                                update_chatbox_feedback("x Wrong! " + PNK + card.word + RST, input);
                                break;
                            }
                            if (k == 'q' || k == 'Q' || k == '\x11') return -1;
                        }
                    } else {
                        st.streak = 0;
                        st.wrong_count++;
                        st.wrong.push_back(card);
                        update_chatbox_feedback("x Wrong! " + PNK + card.word + RST, input);
                    }
                    draw_stats(st, total_cards);
                    draw_topbar(idx, deck.size(), st, total_cards);
                    update_bottom_bar("  [SPACE] next  [Q] quit  ");
                    while (true) {
                        char k = getch();
                        if (k == ' ' || k == '\n') break;
                        if (k == 'q' || k == 'Q' || k == '\x11') return -1;
                    }
                    break;
                }

                if (key == 127 || key == '\b') {
                    if (!input.empty()) input.pop_back();
                } else if (key >= 32 && key <= 126) {
                    if ((int)input.size() < cols() - 24)
                        input += key;
                }
            }
        }

        if (next_pass.empty()) break;
        if ((int)next_pass.size() == (int)deck.size()) break;
        shuffle(next_pass.begin(), next_pass.end(), rng);
        deck = next_pass;
    }

    int answered = st.correct + st.wrong_count;
    show_summary(st, answered);
    while (true) {
        char k = getch();
        if (k == 'q' || k == 'Q' || k == '\x11') return -1;
        if (k == ' ' || k == '\n') return 0;
        if ((k == 'r' || k == 'R') && !st.wrong.empty()) {
            cards = st.wrong;
            return 1;
        }
    }
}

// -------- menu --------

struct MenuChoice { int mode; int cards_per_stage; };

MenuChoice show_main_menu() {
    cout << "\033[2J\033[H" << flush;
    int w = cols(), h = rows();
    int box_w = min(44, w - 8);
    int box_x = (w - box_w) / 2;
    int box_h = 9;
    int box_y = max(1, (h - box_h) / 2);

    int sel = 0;
    int cps = 5;

    while (true) {
        draw_box_top(box_y, box_x, box_w);

        string title = "  teach \u2014 choose mode";
        int pad = (box_w - 2 - (int)title.size()) / 2;
        draw_box_line(box_y + 1, box_x, box_w, string(pad, ' ') + title, BLD);
        draw_box_line(box_y + 2, box_x, box_w, "");

        string classic = (sel == 0 ? "  > Classic Mode" : "    Classic Mode");
        draw_box_line(box_y + 3, box_x, box_w, classic, sel == 0 ? PNK + BLD : WHT);

        string learn_label = "Learn Flow [" + to_string(cps) + "]";
        string learn = (sel == 1 ? "  > " : "    ") + learn_label;
        draw_box_line(box_y + 4, box_x, box_w, learn, sel == 1 ? PNK + BLD : WHT);

        draw_box_line(box_y + 5, box_x, box_w, "");
        draw_box_bottom(box_y + 6, box_x, box_w);

        update_bottom_bar("  [j/k] navigate  [+/-] cards  [SPACE] select  [Q] quit  ");

        char key = getraw();
        if (key == '\x11') return {-1, 0};
        if (key == 'q' || key == 'Q') return {-1, 0};
        if (key == ' ' || key == '\n') {
            if (sel == 0) return {0, 0};
            else return {1, cps};
        }
        if (key == 'j' || key == 'J') sel = (sel + 1) % 2;
        if (key == 'k' || key == 'K') sel = (sel + 1) % 2;
        if (sel == 1) {
            if (key == '+' || key == '=') cps = min(50, cps + 1);
            if (key == '-' || key == '_') cps = max(1, cps - 1);
        }
        if (key == '\033') {
            char s[2];
            if (read(STDIN_FILENO, s, 1) == 1 && s[0] == '[') {
                if (read(STDIN_FILENO, s, 1) == 1) {
                    if (s[0] == 'A' || s[0] == 'B') sel = (sel + 1) % 2;
                    if (sel == 1) {
                        if (s[0] == 'C') cps = min(50, cps + 1);
                        if (s[0] == 'D') cps = max(1, cps - 1);
                    }
                }
            }
        }
    }
}

// -------- flashcard stage --------

void play_flashcards(const vector<Card>& cards, int cards_per_stage, int total_deck = 0) {
    Stats st;
    for (int idx = 0; idx < (int)cards.size(); idx++) {
        const Card& card = cards[idx];
        int def_n;

        cout << "\033[2J\033[H" << flush;
        draw_topbar(idx, cards.size(), st, cards_per_stage, "Flashcard");
        draw_stats(st, cards_per_stage, total_deck);

        int w = cols(), h = rows();
        int cy = max(4, h - 4);
        int sx = max(w - 20, 1);
        int bx = sx - 1;
        int box_w = min(bx - 8, 72);
        if (box_w < 20) box_w = 20;
        int box_x = max(2, (bx - box_w) / 2);

        auto lines = wrap(card.def, box_w - 4);
        def_n = (int)lines.size();
        int box_h = def_n + 3;
        int avail_h = cy - 2;
        int box_y = max(2, 2 + (avail_h - box_h) / 3);

        draw_box_top(box_y, box_x, box_w);
        draw_box_line(box_y + 1, box_x, box_w, "  > Definition:", PNK + BLD);
        for (int i = 0; i < def_n; i++) {
            int ly = box_y + 2 + i;
            if (ly >= cy) break;
            draw_box_line(ly, box_x, box_w, "  " + lines[i], BLD);
        }
        draw_box_bottom(box_y + 2 + def_n, box_x, box_w);

        draw_bottom_box({"[SPACE] reveal answer"});
        update_bottom_bar("  [SPACE] reveal  [Q] quit  ");

        while (true) {
            char key = getch();
            if (key == ' ' || key == '\n') break;
            if (key == 'q' || key == 'Q' || key == '\x11') return;
        }

        draw_bottom_box({"Answer: " + PNK + card.word + RST, "[SPACE] next card"});
        update_bottom_bar("  [SPACE] next  [Q] quit  ");

        while (true) {
            char key = getch();
            if (key == ' ' || key == '\n') break;
            if (key == 'q' || key == 'Q' || key == '\x11') return;
        }
    }
}

// -------- multiple choice stage --------

void play_multiple_choice(const vector<Card>& cards, const vector<Card>& all_cards, Stats& st, int cards_per_stage, int total_deck = 0) {
    unsigned seed = chrono::system_clock::now().time_since_epoch().count();
    default_random_engine rng(seed);

    vector<Card> deck = cards;
    shuffle(deck.begin(), deck.end(), rng);
    int total = (int)cards.size();

    while (!deck.empty()) {
        vector<Card> next_pass;
        for (int idx = 0; idx < (int)deck.size(); idx++) {
            Card& card = deck[idx];
            int def_n;

            vector<string> options;
            options.push_back(card.word);

            vector<Card> pool = all_cards;
            auto it = remove_if(pool.begin(), pool.end(), [&](const Card& c) { return c.word == card.word; });
            pool.erase(it, pool.end());
            shuffle(pool.begin(), pool.end(), rng);

            int distractor_count = min(3, (int)pool.size());
            for (int i = 0; i < distractor_count; i++)
                options.push_back(pool[i].word);

            shuffle(options.begin(), options.end(), rng);

            int correct_idx = -1;
            for (int i = 0; i < (int)options.size(); i++)
                if (options[i] == card.word) { correct_idx = i; break; }

            char labels[] = {'a', 'b', 'c', 'd'};
            vector<string> display_lines;
            for (int i = 0; i < (int)options.size(); i++)
                display_lines.push_back(string(1, labels[i]) + ") " + options[i]);
            display_lines.push_back("[a/b/c/d] answer  [Q] quit");

            cout << "\033[2J\033[H" << flush;
            draw_topbar(idx, deck.size(), st, total, "Multiple Choice");
            draw_stats(st, total, total_deck);

            int w = cols(), h = rows();
            int cy = max(4, h - 4);
            int sx = max(w - 20, 1);
            int bx = sx - 1;
            int box_w = min(bx - 8, 72);
            if (box_w < 20) box_w = 20;
            int box_x = max(2, (bx - box_w) / 2);

            auto lines = wrap(card.def, box_w - 4);
            def_n = (int)lines.size();
            int box_h = def_n + 3;
            int avail_h = cy - 2;
            int box_y = max(2, 2 + (avail_h - box_h) / 3);

            draw_box_top(box_y, box_x, box_w);
            draw_box_line(box_y + 1, box_x, box_w, "  > Definition:", PNK + BLD);
            for (int i = 0; i < def_n; i++) {
                int ly = box_y + 2 + i;
                if (ly >= cy) break;
                draw_box_line(ly, box_x, box_w, "  " + lines[i], BLD);
            }
            draw_box_bottom(box_y + 2 + def_n, box_x, box_w);

            draw_bottom_box(display_lines);

            while (true) {
                char key = getch();
                if (key == 'q' || key == 'Q' || key == '\x11') return;

                for (int i = 0; i < (int)options.size(); i++) {
                    if (key == labels[i] || key == ('1' + i)) {
                        if (i == correct_idx) {
                            st.correct++;
                            st.streak++;
                            st.level[card.word] = max(st.level[card.word], 2);
                            if (st.streak > st.best) st.best = st.streak;
                            draw_bottom_box({PNK + "v Correct!  " + card.word + RST, "[SPACE] next"});
                        } else {
                            st.streak = 0;
                            st.wrong_count++;
                            st.wrong.push_back(card);
                            st.level[card.word] = max(st.level[card.word], 1);
                            next_pass.push_back(card);
                            draw_bottom_box({PPL + "x Wrong!  " + PNK + card.word + RST, "[SPACE] next"});
                        }
                        draw_stats(st, total, total_deck);
                        draw_topbar(idx, deck.size(), st, total, "Multiple Choice");
                        update_bottom_bar("  [SPACE] next  [Q] quit  ");

                        while (true) {
                            char k = getch();
                            if (k == ' ' || k == '\n') break;
                            if (k == 'q' || k == 'Q' || k == '\x11') return;
                        }
                        goto next_card_mc;
                    }
                }
            }
            next_card_mc:;
        }

        if (next_pass.empty()) break;
        if ((int)next_pass.size() == (int)deck.size()) break;
        shuffle(next_pass.begin(), next_pass.end(), rng);
        deck = next_pass;
    }
}

// -------- typing stage (learn flow, wrong-answer cycling) --------

void play_typing_stage(const vector<Card>& cards, Stats& st, int cards_per_stage, int total_deck = 0) {
    unsigned seed = chrono::system_clock::now().time_since_epoch().count();
    default_random_engine rng(seed);

    vector<Card> deck = cards;
    shuffle(deck.begin(), deck.end(), rng);
    int total = cards_per_stage;
    int def_n;

    while (!deck.empty()) {
        vector<Card> next_pass;
        for (int idx = 0; idx < (int)deck.size(); idx++) {
            Card& card = deck[idx];

            cout << "\033[2J\033[H" << flush;
            draw_topbar(idx, deck.size(), st, total, "Typing");
            draw_stats(st, total, total_deck);

            int w = cols(), h = rows();
            int cy = max(4, h - 4);
            int sx = max(w - 20, 1);
            int bx = sx - 1;
            int box_w = min(bx - 8, 72);
            if (box_w < 20) box_w = 20;
            int box_x = max(2, (bx - box_w) / 2);

            auto lines = wrap(card.def, box_w - 4);
            def_n = (int)lines.size();
            int box_h = def_n + 3;
            int avail_h = cy - 2;
            int box_y = max(2, 2 + (avail_h - box_h) / 3);

            draw_box_top(box_y, box_x, box_w);
            draw_box_line(box_y + 1, box_x, box_w, "  > Definition:", PNK + BLD);
            for (int i = 0; i < def_n; i++) {
                int ly = box_y + 2 + i;
                if (ly >= cy) break;
                draw_box_line(ly, box_x, box_w, "  " + lines[i], BLD);
            }
            draw_box_bottom(box_y + 2 + def_n, box_x, box_w);

            draw_chatbox("", "");
            update_bottom_bar("  [SPACE] next  [Q] quit  ");

            string input;
            while (true) {
                update_chatbox_input(input);
                char key = getraw();
                if (key == '\x11') return;

                if (key == '\n' || key == '\r') {
                    if (input.empty()) {
                        st.skipped++;
                        next_pass.push_back(card);
                        update_chatbox_feedback(PNK + "~ " + card.word + RST, "");
                        draw_stats(st, total, total_deck);
                        draw_topbar(idx, deck.size(), st, total, "Typing");
                        update_bottom_bar("  [SPACE] next  [Q] quit  ");

                        while (true) {
                            char k = getch();
                            if (k == ' ' || k == '\n') break;
                            if (k == 'q' || k == 'Q' || k == '\x11') return;
                        }
                        break;
                    }

                    string norm_input = normalize(input);
                    string norm_answer = normalize(card.word);

                    if (norm_input == norm_answer) {
                        st.correct++;
                        st.streak++;
                        st.level[card.word] = max(st.level[card.word], 3);
                        if (st.streak > st.best) st.best = st.streak;
                        update_chatbox_feedback(PNK + "v Correct!" + RST, input);
                    } else if (is_partial_match(norm_input, norm_answer)) {
                        string prompt = "~ \"" + input + "\" -> \"" + card.word + "\"?  [Y/N]";
                        update_chatbox_feedback(prompt, input);
                        draw_stats(st, total, total_deck);
                        draw_topbar(idx, deck.size(), st, total, "Typing");
                        update_bottom_bar("  [Y] correct  [N] wrong  ");
                        while (true) {
                            char k = getch();
                            if (k == 'y' || k == 'Y') {
                                st.correct++;
                                st.streak++;
                                st.level[card.word] = max(st.level[card.word], 3);
                                if (st.streak > st.best) st.best = st.streak;
                                update_chatbox_feedback(PNK + "v Correct!" + RST, input);
                                break;
                            }
                            if (k == 'n' || k == 'N') {
                                st.streak = 0;
                                st.wrong_count++;
                                st.wrong.push_back(card);
                                st.level[card.word] = max(st.level[card.word], 1);
                                next_pass.push_back(card);
                                update_chatbox_feedback(PPL + "x Wrong! " + PNK + card.word + RST, input);
                                break;
                            }
                            if (k == 'q' || k == 'Q' || k == '\x11') return;
                        }
                    } else {
                        st.streak = 0;
                        st.wrong_count++;
                        st.wrong.push_back(card);
                        st.level[card.word] = max(st.level[card.word], 1);
                        next_pass.push_back(card);
                        update_chatbox_feedback(PPL + "x Wrong! " + PNK + card.word + RST, input);
                    }

                    draw_stats(st, total, total_deck);
                    draw_topbar(idx, deck.size(), st, total, "Typing");
                    update_bottom_bar("  [SPACE] next  [Q] quit  ");
                    while (true) {
                        char k = getch();
                        if (k == ' ' || k == '\n') break;
                        if (k == 'q' || k == 'Q' || k == '\x11') return;
                    }
                    break;
                }

                if (key == 127 || key == '\b') {
                    if (!input.empty()) input.pop_back();
                } else if (key >= 32 && key <= 126) {
                    if ((int)input.size() < cols() - 24)
                        input += key;
                }
            }
        }

        if (next_pass.empty()) break;
        if ((int)next_pass.size() == (int)deck.size()) break;
        shuffle(next_pass.begin(), next_pass.end(), rng);
        deck = next_pass;
    }
}

// -------- learn flow orchestrator --------

int play_learn_flow(vector<Card>& all_cards, int cards_per_stage) {
    if (cards_per_stage < 1) cards_per_stage = 1;

    unsigned seed = chrono::system_clock::now().time_since_epoch().count();
    default_random_engine rng(seed);
    shuffle(all_cards.begin(), all_cards.end(), rng);

    int total_deck = (int)all_cards.size();
    if (cards_per_stage > total_deck) cards_per_stage = total_deck;

    Stats st;
    for (auto& c : all_cards) st.level[c.word] = 0;

    bool any_progress = true;
    while (any_progress) {
        vector<Card> batch;
        for (int i = 0; i < total_deck && (int)batch.size() < cards_per_stage; i++)
            if (st.level[all_cards[i].word] < 3)
                batch.push_back(all_cards[i]);

        if (batch.empty()) break;

        play_flashcards(batch, cards_per_stage, total_deck);
        play_multiple_choice(batch, all_cards, st, cards_per_stage, total_deck);
        play_typing_stage(batch, st, cards_per_stage, total_deck);

        any_progress = false;
        for (auto& c : batch)
            if (st.level[c.word] >= 3) any_progress = true;
    }

    int completed = 0;
    for (auto& kv : st.level) if (kv.second >= 3) completed++;
    show_summary(st, completed, total_deck);

    while (true) {
        char k = getch();
        if (k == 'q' || k == 'Q' || k == '\x11') return -1;
        if (k == ' ' || k == '\n') return 0;
        if ((k == 'r' || k == 'R') && !st.wrong.empty()) {
            vector<Card> unique_wrong;
            for (auto& c : st.wrong) {
                bool found = false;
                for (auto& uc : unique_wrong)
                    if (uc.word == c.word) { found = true; break; }
                if (!found) unique_wrong.push_back(c);
            }
            all_cards = unique_wrong;
            return 1;
        }
    }
}

// -------- main --------

int main(int argc, char** argv) {
    if (argc != 2) {
        cerr << "usage: " << argv[0] << " <file.txt>\n";
        return 1;
    }

    auto cards = load_cards(argv[1]);
    raw_mode();

    MenuChoice choice = show_main_menu();
    if (choice.mode == -1) return 0;

    if (choice.mode == 0) {
        vector<Card> current = cards;
        while (true) {
            int result = play_round(current);
            if (result == -1) break;
            if (result == 0) current = cards;
        }
    } else {
        vector<Card> current = cards;
        while (true) {
            int result = play_learn_flow(current, choice.cards_per_stage);
            if (result == -1) break;
            if (result == 0) current = cards;
        }
    }

    return 0;
}
