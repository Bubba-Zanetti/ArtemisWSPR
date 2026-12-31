#pragma once
#include <QDateTime>
#include <QList>

#include <algorithm>
#include <cmath>

namespace artemiswspr {

// How far off this PC's clock seems, judged from the stations decoded lately. The middle
// value is used, so that one station with a wrong clock of its own doesn't matter.
class ClockHealth {
public:
    enum Verdict { Unknown, Good, Marginal, Bad, TooFew };

    void add(const QDateTime& slotUtc, double dt) {
        m_seen.append({slotUtc, dt});
        const QDateTime oldest = slotUtc.addSecs(-10 * 60);
        m_seen.removeIf([&](const Seen& s) { return s.slotUtc < oldest; });
    }
    int stations() const { return int(m_seen.size()); }
    double middle() const {
        QList<double> v;
        for (const Seen& s : m_seen) v.append(s.dt);
        if (v.isEmpty()) return 0;
        std::sort(v.begin(), v.end());
        const qsizetype n = v.size();
        return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
    }
    Verdict verdict() const {
        if (m_seen.isEmpty()) return Unknown;
        const double a = std::fabs(middle());
        if (a < 1.0) return Good;
        if (m_seen.size() < 3) return TooFew;      // it may be their clock, not ours
        return a < 2.0 ? Marginal : Bad;
    }

private:
    struct Seen { QDateTime slotUtc; double dt; };
    QList<Seen> m_seen;
};

} // namespace artemiswspr
