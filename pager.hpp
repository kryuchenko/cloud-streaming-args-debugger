#pragma once

#include <algorithm>

// Chooses the visible page of a text that is longer than its panel. Pages turn
// by themselves, because the keyboard may not reach a streamed application.
class Pager
{
  public:
    static constexpr unsigned long long kPageMs = 8000;
    static constexpr unsigned long long kPauseAfterKeyMs = 60000;

    // Starts a new text on its first page, or on the last one and staying there.
    void Reset(bool at_end)
    {
        page_ = at_end ? kLastPage : 0;
        automatic_ = !at_end;
        next_turn_ms_ = 0;
    }

    // Call once per frame. Returns the page to show, from 0. `hold` keeps the
    // current page, for example while a command is being typed.
    int Update(int pages, unsigned long long now_ms, bool hold)
    {
        pages_ = (std::max)(pages, 1);
        page_ = (std::min)(page_, pages_ - 1);
        if (next_turn_ms_ == 0 || (hold && next_turn_ms_ < now_ms + kPageMs))
            next_turn_ms_ = now_ms + kPageMs;
        if (automatic_ && now_ms >= next_turn_ms_)
        {
            page_ = (page_ + 1) % pages_;
            next_turn_ms_ = now_ms + kPageMs;
        }
        return page_;
    }

    // PgUp and PgDn.
    void Turn(int delta, unsigned long long now_ms)
    {
        page_ = (std::clamp)(page_ + delta, 0, pages_ - 1);
        next_turn_ms_ = now_ms + kPauseAfterKeyMs;
    }

  private:
    static constexpr int kLastPage = 1 << 30;

    int page_ = 0;
    int pages_ = 1;
    bool automatic_ = true;
    unsigned long long next_turn_ms_ = 0;
};

// First visible line of a page. The last page is filled with preceding lines.
inline int FirstLineOfPage(int page, int lines, int lines_per_page)
{
    return (std::max)(0, (std::min)(page * lines_per_page, lines - lines_per_page));
}
