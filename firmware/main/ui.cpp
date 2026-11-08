#include "ui.h"
#include "settings.h"
#include "display.h"
#include "status_icons.h"

#include <chrono>
#include <tuple>

#include "esp_log.h"

namespace {
    auto& ui = kSettings.mUi;
    void updownUiState(int add, int size) {
        ui.mState[ui.mDepth] = (ui.mState[ui.mDepth] + size + add) % size;
    }
    int curIndex(std::size_t size) {
        return ui.mState[ui.mDepth] >= size ? 0 : ui.mState[ui.mDepth];
    }
}

namespace UI {

void renderHeader(Display& mDisplay, const std::string& name, size_t size) {
    // Text size for all the Menu
    mDisplay.setTextSize(size);

    // Print the menu title on top, centered
    mDisplay.setTextColor(1, 0);
    const auto w = mDisplay.getTextRect(name.c_str()).w;
    mDisplay.setCursor((mDisplay.WIDTH - w) / 2, mDisplay.getCursorY());
    mDisplay.println(name.c_str());
    // Underscore the title then leave a gap
    mDisplay.drawFastHLine((mDisplay.WIDTH - w) / 2, mDisplay.getCursorY(), w, 1);
    mDisplay.setCursor(mDisplay.getCursorX(), mDisplay.getCursorY() + 5);
}

namespace {
    constexpr int kPopupLineH = 16, kPopupPad = 8, kPopupMargin = 10;

    std::vector<std::string_view> popupLines(const char* msg) {
        std::vector<std::string_view> lines;
        for (std::string_view rest{msg}; !rest.empty();) {
            const auto end = rest.find('\n');
            lines.push_back(rest.substr(0, end));
            rest = end == rest.npos ? std::string_view{} : rest.substr(end + 1);
        }
        return lines;
    }
    Rect popupBox(size_t lines) {
        const int h = lines * kPopupLineH + 2 * kPopupPad;
        return {kPopupMargin, static_cast<uint8_t>((Display::HEIGHT - h) / 2),
                Display::WIDTH - 2 * kPopupMargin, static_cast<uint8_t>(h)};
    }
}

Rect popupRect(const char* msg) {
    return popupBox(popupLines(msg).size());
}

void renderPopup(Display& mDisplay, const char* msg) {
    // Split in lines ('\n'), each one centered inside a framed box
    const auto lines = popupLines(msg);

    mDisplay.setFont(nullptr); // The watchface leaves its own font set
    mDisplay.setTextSize(2);
    mDisplay.setTextWrap(false);
    const auto box = popupBox(lines.size());
    const int kMargin = box.x, kPad = kPopupPad, kLineH = kPopupLineH;
    const int boxW = box.w, boxH = box.h, boxY = box.y;

    mDisplay.fillRect(kMargin, boxY, boxW, boxH, 0);
    mDisplay.drawRect(kMargin, boxY, boxW, boxH, 1);
    mDisplay.drawRect(kMargin + 1, boxY + 1, boxW - 2, boxH - 2, 1);

    mDisplay.setTextColor(1, 0);
    for (auto i = 0; i < lines.size(); i++) {
        const std::string line{lines[i]};
        const auto w = mDisplay.getTextRect(line.c_str()).w;
        mDisplay.setCursor((mDisplay.WIDTH - w) / 2, boxY + kPad + i * kLineH);
        mDisplay.print(line.c_str());
    }
    mDisplay.setTextWrap(true);
}

void renderIcons(Display& mDisplay, uint8_t icons) {
    const auto& a = StatusIcons::kArea;
    mDisplay.fillRect(a.x, a.y, a.w, a.h, 0);
    for (uint8_t i = 0; i < StatusIcons::COUNT; i++) {
        if (icons & (1 << i))
            mDisplay.drawBitmap(a.x + i * StatusIcons::kSize, a.y, StatusIcons::kBitmaps[i].data(),
                                StatusIcons::kSize, StatusIcons::kSize, 1);
    }
}

namespace {
    std::string nameOf(const Any& item) {
        return std::visit([](const auto& e) -> std::string {
            if constexpr (has_name<decltype(e)>::value)
                return e.name();
            return "NO_NAME";
        }, item);
    }
    // The actual element behind the wrappers (Indent, Optional)
    const Any& refOf(const Any& item) {
        return std::visit([&](const auto& e) -> const Any& {
            if constexpr (has_ref<decltype(e)>::value)
                return e.ref();
            return item;
        }, item);
    }
    bool visible(const Any& item) {
        return std::visit([](const auto& e) -> bool {
            if constexpr (has_visible<decltype(e)>::value)
                return e.visible();
            return true;
        }, item);
    }
}

const Any* Sub::sub(uint8_t index) const {
    if (index >= items.size())
        return nullptr;
    return items.data() + index;
}
void Sub::button_menu() const {
    // Nothing to press when it is empty, or all of it is hidden
    if (items.empty() || !visible(items[index()]))
        return;

    // Resolve the ref before sending the button
    const auto& item = refOf(items[index()]);

    std::visit([&](const auto& e) {
        bool captureInput = false;
        if constexpr (has_capture_input<decltype(e)>::value)
            captureInput = e.capture_input();
        if (captureInput) {
            // Increase depth and let the sub handle it
            ui.mState[ui.mDepth++] = index();
        } else if constexpr (has_button<decltype(e)>::value) {
            e.button(Touch::MENU);
        } else if constexpr (has_button_menu<decltype(e)>::value) {
            e.button_menu();
        } else {
            ESP_LOGE("","Unimplemented!");
        }
    }, item);
}
void Sub::button_updown(int b) const {
    // To the next entry in that direction that is shown
    const int size = items.size();
    int ind = index();
    for (auto i = 0; i < size; i++) {
        ind = (ind + size - b) % size;
        if (visible(items[ind]))
            break;
    }
    ui.mState[ui.mDepth] = ind;
}

int Sub::index() const {
    // The entries keep their index while hidden. If the selected one is, take the next
    const int size = items.size();
    int ind = curIndex(size);
    for (auto i = 0; i < size && !visible(items[ind]); i++)
        ind = (ind + 1) % size;
    return ind;
}


std::string Indent::name() const { return " " + nameOf(mSub[0]); }
const Any& Indent::ref() const { return refOf(mSub[0]); }

Optional::Optional(bool& flag, Any item)
    : Optional([&flag]{ return flag; }, std::move(item)) {}
Optional::Optional(std::function<bool()> visible, Any item)
    : mVisible(std::move(visible)) {
    mSub.emplace_back(std::move(item));
}
std::string Optional::name() const { return nameOf(mSub[0]); }
const Any& Optional::ref() const { return refOf(mSub[0]); }

void Menu::render(Display& mDisplay) const {
    renderHeader(mDisplay, baseName);
    
    const auto ind = index();
    for(auto i = 0; i < items.size(); i++) {
        if (!visible(items[i]))
            continue;
        if (i == ind) {
            mDisplay.setTextColor(0, 1);
        } else {
            mDisplay.setTextColor(1, 0);
        }
        mDisplay.println(nameOf(items[i]).c_str());
    }
}

void Number::render(Display& mDisplay) const {
    renderHeader(mDisplay, baseName);

    mDisplay.println();
    // auto w = mDisplay.getTextRect(std::to_string(get()).c_str).w;
    mDisplay.println(" /\\ ");
    mDisplay.print("  ");
    mDisplay.println(get());
    mDisplay.println(" \\/ ");
}

namespace {
    struct DateField {
        bool center;
        const char *pre, *mid;
        uint8_t ind; // In tmElements_t
        uint16_t add;
        uint8_t first, last;
        int8_t sub; // The field that goes down when this one underflows
        const char *end;
    };
    constexpr std::array<DateField, 6> kDateTime = {{
        {true, " ", "%02d", 2, 0, 0, 23, 3, ""},
        {false, ":", "%02d", 1, 0, 0, 59, 0, ""},
        {false, ":", "%02d", 0, 0, 0, 59, 1, "\n\n\n"},
        {true, "", "%02d", 4, 0, 1, 28, 4, ""},
        {false, "/", "%02d", 5, 0, 1, 12, 5, ""},
        {false, "/", "%04d", 6, 1970, 0, 255, -1, "\n\n\n"},
    }};
}

void DateTime::button_menu() const{
    updownUiState(1, kDateTime.size());
}
void DateTime::button_updown(int v) const{
    // Take current selected item up/down
    const auto selected = curIndex(kDateTime.size());
    auto cur = mTime.getElements();
    const auto curCast = reinterpret_cast<uint8_t *>(&cur);

    // In order to allow recursive entry, make a lambda
    const std::function<void(size_t, int)> updateEntry = [&](size_t index, int add) -> void {
        const auto& field = kDateTime[index];
        uint8_t& val = curCast[field.ind];
        if (val == field.first && add == -1) {
            val = field.last;
            // When it underflows, will we remove 1 from prev
            if (field.sub != -1) {
                updateEntry(field.sub, -1);
            }
        } else {
            // If the val overflows, it naturally converts to proper date
            val += add;
        }
    };
    updateEntry(selected, v);

    // Calculate diff and set that adjustment
    mTime.adjustTime(static_cast<int32_t>(makeTime(cur)) - mTime.getTimeval().tv_sec - mTime.getMinutesWest() * 60);
}
void DateTime::render(Display& mDisplay) const {
    renderHeader(mDisplay, baseName);

    mDisplay.println();

    // Fixed width size
    const auto w = mDisplay.getTextRect("00/00/0000").w;

    const auto selected = curIndex(kDateTime.size());
    const auto& time = mTime.getElements();
    const auto timeCast = reinterpret_cast<const uint8_t*>(&time);

    mDisplay.print("\n");

    for (auto i=0; i<kDateTime.size(); i++) {
        const auto& [center, pre, mid, ind, add, _first, _last, _sub, end] = kDateTime[i];
        if (center)
            mDisplay.setCursor((mDisplay.WIDTH - w) / 2, mDisplay.getCursorY());
        mDisplay.print(pre);
        char text[6];
        snprintf(text, sizeof(text), mid, timeCast[ind] + add);
        const auto textSize = strlen(text);
        if (i == selected) {
            // Draw /\ and \/
            const auto x = mDisplay.getCursorX(), y = mDisplay.getCursorY();
            mDisplay.setCursor(x, y - 2 * 8);
            if (textSize == 4)
                mDisplay.print(" ");
            mDisplay.print("/\\");
            mDisplay.setCursor(x, y + 2 * 8);
            if (textSize == 4)
                mDisplay.print(" ");
            mDisplay.print("\\/");
            mDisplay.setCursor(x, y);
            mDisplay.setTextColor(0, 1);
        }
        mDisplay.printf(text);
        mDisplay.setTextColor(1, 0);
        mDisplay.printf(end);
    }

    // Day of the week
    const auto weekday = dayStr(timeCast[3]);
    const auto w_dayofWeek = mDisplay.getTextRect(weekday).w;
    mDisplay.setCursor((mDisplay.WIDTH - w_dayofWeek) / 2, mDisplay.getCursorY());
    mDisplay.printf(weekday);
}

namespace {
    enum class Field : uint8_t {
        Enabled, Mode, Hour, Minute, // All of them
        Day, Month, Year, // Single
        Monday, Sunday = Monday + 6, // Weekly
        Sound, Vibration, Ring,
    };
    constexpr char kDays[] = "SMTWTFS";

    // The ones the alarm has, in the order MENU visits them
    std::vector<Field> fieldsOf(const Alarm& a) {
        using enum Field;
        std::vector<Field> fields{Enabled, Mode, Hour, Minute};
        if (a.mMode == Alarm::Mode::Single)
            fields.insert(fields.end(), {Day, Month, Year});
        if (a.mMode == Alarm::Mode::Weekly)
            for (auto f = int(Monday); f <= int(Sunday); f++)
                fields.push_back(Field(f));
        fields.insert(fields.end(), {Sound, Vibration, Ring});
        return fields;
    }
    uint8_t dayBit(Field f) { return 1 << ((int(f) - int(Field::Monday) + 1) % 7); }

    void cycle(uint8_t& v, int add, int first, int last) {
        const int count = last - first + 1;
        v = first + (v - first + add + count) % count;
    }
    template<typename E>
    void cycle(E& e, int add) {
        auto index = uint8_t(magic_enum::enum_index(e).value_or(0));
        cycle(index, add, 0, magic_enum::enum_count<E>() - 1);
        e = magic_enum::enum_value<E>(index);
    }
    template<typename E>
    std::string label(E e) {
        auto name = magic_enum::enum_name(e);
        if (name.starts_with('_'))
            name.remove_prefix(1);
        return std::string(name);
    }
    std::string format(const char* format, int a, int b) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), format, a, b);
        return buf;
    }
}

std::string AlarmEdit::name() const {
    const auto& a = mAlarm;
    const auto time = format("%02d:%02d", a.mHour, a.mMinute);
    const std::string on = a.mEnabled ? "X " : "O ";
    if (a.isTimer())
        return on + label(a.mMode) + " " + time;
    if (a.mMode == Alarm::Mode::Single)
        return on + time + format(" %02d/%02d", a.mDay, a.mMonth);
    std::string days;
    for (auto i = 1; i <= 7; i++)
        days += (a.mDays >> (i % 7)) & 1 ? kDays[i % 7] : '-';
    return on + time + " " + days;
}

void AlarmEdit::button_menu() const {
    updownUiState(1, fieldsOf(mAlarm).size());
}

void AlarmEdit::button_back() const {
    ui.mState[ui.mDepth--] = 0;
    kSettings.mStore.mLastCheck = 0; // Saved at the end of this wake
}

void AlarmEdit::button_updown(int v) const {
    auto& a = mAlarm;
    const auto fields = fieldsOf(a);
    const auto field = fields[curIndex(fields.size())];

    // A date that passed is moved to today
    const auto refreshDate = [&] {
        const auto& t = mTime.getElements();
        if (std::tie(a.mYear, a.mMonth, a.mDay) < std::tie(t.Year, t.Month, t.Day))
            std::tie(a.mYear, a.mMonth, a.mDay) = std::tie(t.Year, t.Month, t.Day);
    };
    const auto lastDay = [&] {
        namespace ch = std::chrono;
        const auto date = ch::year{1970 + a.mYear} / ch::month{a.mMonth} / ch::last;
        return int(static_cast<unsigned>(date.day()));
    };

    switch (field) {
    case Field::Enabled:
        if (a.mEnabled) {
            a.mEnabled = false;
            break;
        }
        refreshDate();
        a.enable(mTime.getTimeval().tv_sec);
        break;
    case Field::Mode:
        a.mEnabled = false;
        cycle(a.mMode, v);
        refreshDate();
        break;
    // A timer starts again when it is switched on
    case Field::Hour:
        a.mEnabled = a.mEnabled && !a.isTimer();
        cycle(a.mHour, v, 0, 23);
        break;
    case Field::Minute:
        a.mEnabled = a.mEnabled && !a.isTimer();
        cycle(a.mMinute, v, 0, 59);
        break;
    case Field::Day: cycle(a.mDay, v, 1, lastDay()); break;
    case Field::Month: cycle(a.mMonth, v, 1, 12); break;
    case Field::Year: cycle(a.mYear, v, 2024 - 1970, 2099 - 1970); break;
    case Field::Sound:
        cycle(a.mSound, v);
        mPreview();
        break;
    case Field::Vibration: a.mVib = !a.mVib; break;
    case Field::Ring: cycle(a.mRing, v); break;
    default: a.mDays ^= dayBit(field); break;
    }
    a.mDay = std::min<int>(a.mDay, lastDay());
}

void AlarmEdit::render(Display& mDisplay) const {
    renderHeader(mDisplay, baseName);

    const auto& a = mAlarm;
    const auto fields = fieldsOf(a);
    const auto selected = fields[curIndex(fields.size())];
    const auto put = [&](Field field, const std::string& text) {
        if (field == selected)
            mDisplay.setTextColor(0, 1);
        mDisplay.print(text.c_str());
        mDisplay.setTextColor(1, 0);
    };

    put(Field::Enabled, a.mEnabled ? "ON" : "OFF");
    mDisplay.print(" ");
    put(Field::Mode, label(a.mMode));
    mDisplay.print("\n\n");

    mDisplay.print(a.mMode == Alarm::Mode::Timer ? "In " : a.mMode == Alarm::Mode::Repeat ? "Every " : "At ");
    put(Field::Hour, format("%02d", a.mHour, 0));
    mDisplay.print(":");
    put(Field::Minute, format("%02d", a.mMinute, 0));
    mDisplay.println();

    if (a.mMode == Alarm::Mode::Single) {
        mDisplay.print("On ");
        put(Field::Day, format("%02d", a.mDay, 0));
        mDisplay.print("/");
        put(Field::Month, format("%02d", a.mMonth, 0));
        mDisplay.print("/");
        put(Field::Year, format("%d", 1970 + a.mYear, 0));
    } else if (a.mMode == Alarm::Mode::Weekly) {
        for (auto i = 1; i <= 7; i++)
            mDisplay.printf("%c ", kDays[i % 7]);
        mDisplay.println();
        for (auto f = int(Field::Monday); f <= int(Field::Sunday); f++) {
            put(Field(f), a.mDays & dayBit(Field(f)) ? "X" : "-");
            mDisplay.print(" ");
        }
    }
    mDisplay.print("\n\n");

    mDisplay.print("Sound ");
    put(Field::Sound, label(a.mSound));
    mDisplay.print("\nVibrate ");
    put(Field::Vibration, a.mVib ? "ON" : "OFF");
    mDisplay.print("\nRing ");
    put(Field::Ring, label(a.mRing));
    mDisplay.print("\n\n");

    if (!a.mEnabled)
        return;
    const int west = mTime.getMinutesWest();
    if (const auto at = a.next(mTime.getMinute(), west)) {
        tmElements_t t;
        breakTime((time_t(*at) + west) * 60, t);
        mDisplay.print(format("Next %02d/%02d ", t.Day, t.Month).c_str());
        mDisplay.print(format("%02d:%02d", t.Hour, t.Minute).c_str());
    } else {
        mDisplay.print("Never rings");
    }
}

void BatteryGraph::render(Display& mDisplay) const {
    renderHeader(mDisplay, baseName);

    const auto& history = kSettings.mBatteryHistory;
    // One pixel per 1%, and at least a week wide
    constexpr int kX = 24, kY = 28, kW = 172, kH = 100;
    const int span = std::max(history.mCount - 1, 7);

    mDisplay.setTextSize(1);
    mDisplay.drawFastVLine(kX - 3, kY, kH + 3, 1);
    mDisplay.drawFastHLine(kX - 3, kY + kH + 2, kW + 4, 1);
    for (const int percent : {0, 50, 100}) {
        const int y = kY + kH - percent;
        mDisplay.drawFastHLine(kX - 5, y, 2, 1);
        mDisplay.setCursor(0, y - 3);
        mDisplay.printf("%3d", percent);
    }
    for (int i = 0; i < history.mCount; i++)
        mDisplay.fillRect(kX + i * kW / span - 1, kY + kH - (history.mPercent[i] + 5) / 10 - 1, 3, 3, 1);
    const auto days = format("%d days", span, 0);
    mDisplay.setCursor(mDisplay.WIDTH - days.size() * 6, kY + kH + 6);
    mDisplay.print(days.c_str());

    mDisplay.setTextSize(2);
    mDisplay.setCursor(0, 148);
    mDisplay.printf("Now %.1f%%\n", mBattery.mCurPercent * 0.1);
    const auto perDay = history.perDay();
    if (!perDay) {
        mDisplay.print("Avg after 1 day");
        return;
    }
    mDisplay.printf("Avg %+.2f%%/day\n", *perDay * 0.1);
    if (*perDay < 0) {
        const float left = mBattery.mCurPercent / -*perDay;
        mDisplay.printf("Left %.*f days", left < 10 ? 1 : 0, left);
    } else {
        mDisplay.print("Not discharging");
    }
}

} // namespace UI
