#pragma once

namespace ws {

enum class View { Daily, Hourly, Weekly, Sun };

constexpr int kViewCount = 4;

// Which screen is showing. Swipes and taps move through the views in order and
// wrap around; the UI layer renders whatever current() says.
class ViewState {
public:
    View current() const { return current_; }
    void next() { current_ = static_cast<View>((static_cast<int>(current_) + 1) % kViewCount); }
    void prev() { current_ = static_cast<View>((static_cast<int>(current_) + kViewCount - 1) % kViewCount); }
    void select(View v) { current_ = v; }

private:
    View current_ = View::Daily;
};

}  // namespace ws
