// The Peel Background page's row (picture_page.cpp): there from the first look
// on, and got back when Sony's list has let go of it.
//
// Settings gives a row the height of what is in it as its box gets ready
// (system_settings_core 0x810137AE), a frame after the page is made: an empty
// one's is 0. And PAF's list holds only rows that show (0x810F498C): a page
// whose one row has no height has no row, and nothing makes it again. So the
// row is filled the first time the page is seen, before anything else is done
// for it; and one that isn't there is given its height, which makes it again,
// and filled in the same tick.
// No system calls: tests/picture_page runs it against a list that does that.
#pragma once

// List: item() is the row's widget or nothing; give() sets its height.
template <class List>
auto rowThere(List& l) -> decltype(l.item()) {
    const auto w = l.item();
    if (w) return w;
    l.give();
    return l.item();
}
