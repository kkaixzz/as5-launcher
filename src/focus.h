#pragma once
// AS5 spatial focus engine. Screens register focusable rectangles while they
// draw; the next frame's directional input moves to the nearest item in that
// direction. Items carry a group (a row, a column, a list) and the engine
// remembers the last focused item of every group, so going down and back up
// returns to where you were.
#include <vector>
#include <map>
#include <math.h>

struct FocusItem { int id; int group; float x, y, w, h; };

class Focus {
public:
    void begin() { m_cur.clear(); }
    void add(int id, int group, float x, float y, float w, float h) {
        FocusItem f; f.id = id; f.group = group; f.x = x; f.y = y; f.w = w; f.h = h;
        m_cur.push_back(f);
    }
    void end() {
        m_prev = m_cur;
        if (m_prev.empty()) return;
        if (!find(m_focus)) setFocus(m_prev[0].id);
        else if (const FocusItem* f = find(m_focus)) m_mem[f->group] = m_focus;
    }
    int id() const { return m_focus; }
    bool is(int id) const { return m_focus == id; }
    void set(int id) { setFocus(id); }
    void forget(int group) { m_mem.erase(group); }
    int group() const { const FocusItem* f = find(m_focus); return f ? f->group : -1; }
    int remembered(int group) const {
        std::map<int, int>::const_iterator it = m_mem.find(group);
        return it == m_mem.end() ? -1 : it->second;
    }
    unsigned changes() const { return m_changes; }
    const FocusItem* find(int id) const {
        for (size_t i = 0; i < m_prev.size(); i++) if (m_prev[i].id == id) return &m_prev[i];
        return nullptr;
    }
    bool empty() const { return m_prev.empty(); }

    // dx/dy in -1..1, one of them zero. Returns true when the focus moved.
    bool move(int dx, int dy) {
        const FocusItem* c = find(m_focus);
        if (!c) {
            if (!m_prev.empty()) { setFocus(m_prev[0].id); return true; }
            return false;
        }
        float cx = c->x + c->w * 0.5f, cy = c->y + c->h * 0.5f;
        const FocusItem* best = nullptr;
        float bestScore = 1e30f;
        for (size_t i = 0; i < m_prev.size(); i++) {
            const FocusItem& f = m_prev[i];
            if (f.id == c->id) continue;
            float fx = f.x + f.w * 0.5f, fy = f.y + f.h * 0.5f;
            float primary, ortho;
            if (dx != 0) { primary = (fx - cx) * (float)dx; ortho = fabsf(fy - cy); }
            else { primary = (fy - cy) * (float)dy; ortho = fabsf(fx - cx); }
            if (primary <= 1.0f) continue;
            float score = primary + ortho * (dx != 0 ? 4.0f : 1.5f);
            if (dx != 0 && f.group != c->group) score += 100000.0f;   // stay inside the row when possible
            if (score < bestScore) { bestScore = score; best = &f; }
        }
        if (!best) return false;
        int target = best->id;
        if (best->group != c->group) {
            int mem = remembered(best->group);
            if (mem >= 0 && find(mem)) target = mem;
        }
        setFocus(target);
        return true;
    }

private:
    void setFocus(int id) {
        if (id != m_focus) { m_focus = id; m_changes++; }
        const FocusItem* f = find(id);
        if (f) m_mem[f->group] = id;
    }
    std::vector<FocusItem> m_cur, m_prev;
    int m_focus = -1;
    unsigned m_changes = 0;
    std::map<int, int> m_mem;
};
