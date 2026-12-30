// The finger a panel follows. Each finger has a tap of its own in PAF, by its number
// (libpaf 0xE0A70), so one resting on the screen, a thumb at its edge, keeps nothing from
// another. No system calls: tests/slots runs it.
#pragma once

#include <stdint.h>

struct Finger {
    bool down, landed;  // on the screen now; since the last look
    int x, y;           // in pixels
};

class FingerWatch {
public:
    // Each look: the fingers on the screen, n of them, id, x and y each (the panel is 1920 x
    // 1088). busy: the one followed is doing something, so a new one isn't followed instead.
    // Landed while busy: the one before has lifted between the two looks.
    template <class Report>
    Finger look(const Report* t, int n, bool busy) {
        n = n < 0 ? 0 : n > kMost ? kMost : n;
        int at = -1;
        for (int i = 0; i < n; i++)
            if (m_id == t[i].id) at = i;
        bool landed = false;
        for (int i = 0; i < n && !landed && (at < 0 || !busy); i++) {
            if (was(t[i].id)) continue;
            at = i;
            landed = true;
        }
        m_id = at < 0 ? -1 : t[at].id;
        m_count = n;
        for (int i = 0; i < n; i++) m_was[i] = t[i].id;
        const Finger f = {at >= 0, landed, at < 0 ? 0 : t[at].x / 2, at < 0 ? 0 : t[at].y / 2};
        return f;
    }

private:
    enum { kMost = 8 };
    bool was(int id) const {
        for (int i = 0; i < m_count; i++)
            if (m_was[i] == id) return true;
        return false;
    }
    int m_id = -1, m_was[kMost] = {}, m_count = 0;
};
