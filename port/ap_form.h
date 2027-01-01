#pragma once
/* The page where the server's address and the player's name are typed, in the game: what is on it and what each key does to it. The
 * drawing is in ap_view.cpp. A keyboard types into the field; a controller opens the letters and picks them. No Windows calls. */
#include <cstdint>
#include <string>

enum class ApKey { Up, Down, Left, Right, Accept, Back, Delete, DeleteAfter, Home, End, Shift };     /* Delete takes the letter before the mark */
enum class ApAsk { Nothing, Connect, Disconnect, Close };
struct ApLogin { std::string server = "archipelago.gg:", name, password; bool hide = false; };

struct ApForm {
    enum Row { SERVER, NAME, PASSWORD, HIDE, CONNECT, CLOSE, ROWS };
    static constexpr int FIELDS = 3, LETTER_COLUMNS = 10, LETTER_ROWS = 5;
    static constexpr size_t LONGEST[FIELDS] = {120, 32, 64};

    int row = SERVER; std::u32string field[FIELDS]; size_t mark = 0;        /* where the next letter goes */
    bool hide = false, linked = false, letters = false, shift = false; int at_x = 0, at_y = 1;
    uint64_t version = 1;

    void open(const ApLogin& l, bool linked);
    ApLogin login() const;
    ApAsk key(ApKey k, bool controller);
    void type(char32_t c);                                  /* a letter from the keyboard or the clipboard */
    std::u32string shown(int f) const;                      /* what the player sees: dots for the password and a hidden address */
    std::u32string letter(int x, int y) const;              /* on the controller's letters; the last line: Shift, Space, Delete, Done */
private:
    void go(int to);
    ApAsk letter_key(ApKey k);
};
std::u32string ap_utf32(const std::string& s);
std::string ap_utf8(const std::u32string& s);
