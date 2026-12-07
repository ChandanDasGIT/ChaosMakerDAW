#include "common/audiofile/flacwriter.h"

#include "common/audiofile/md5.h"
#include "common/audiofile/wavwriter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <numbers>
#include <stdexcept>

namespace audiofile {
namespace {

constexpr int BlockSize = 4096;
constexpr int MaxLpcOrder = 8;
constexpr int LpcPrecision = 15;
constexpr int MaxPartitionOrder = 8;

class BitWriter {
public:
    void put(std::uint64_t value, int bits)
    {
        while (bits > 32) { put(value >> (bits - 32), 32); bits -= 32; }
        if (bits <= 0) return;
        m_acc = (m_acc << bits) | (value & ((std::uint64_t(1) << bits) - 1));
        m_count += bits;
        while (m_count >= 8) {
            m_count -= 8;
            m_bytes.push_back(std::uint8_t(m_acc >> m_count));
        }
    }
    void putSigned(std::int64_t value, int bits) { put(std::uint64_t(value), bits); }
    void zeros(std::uint64_t count)
    {
        while (count > 0) {
            const int n = int(std::min<std::uint64_t>(count, 32));
            put(0, n);
            count -= std::uint64_t(n);
        }
    }
    void align() { if (m_count > 0) put(0, 8 - m_count); }
    const std::vector<std::uint8_t>& bytes() const { return m_bytes; }

private:
    std::vector<std::uint8_t> m_bytes;
    std::uint64_t m_acc = 0;
    int m_count = 0;
};

std::uint8_t crc8(const std::uint8_t* data, std::size_t n)
{
    std::uint8_t crc = 0;
    for (std::size_t i = 0; i < n; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) crc = std::uint8_t((crc & 0x80) ? (crc << 1) ^ 0x07 : crc << 1);
    }
    return crc;
}

std::uint16_t crc16(const std::uint8_t* data, std::size_t n)
{
    std::uint16_t crc = 0;
    for (std::size_t i = 0; i < n; ++i) {
        crc ^= std::uint16_t(data[i] << 8);
        for (int b = 0; b < 8; ++b) crc = std::uint16_t((crc & 0x8000) ? (crc << 1) ^ 0x8005 : crc << 1);
    }
    return crc;
}

std::uint64_t fold(std::int64_t r) { return r >= 0 ? std::uint64_t(r) << 1 : (std::uint64_t(-(r + 1)) << 1) | 1; }

// How the residual is split and each part's Rice parameter.
struct RicePlan {
    int method = 0;              // 0: 4-bit parameters, 1: 5-bit
    int order = 0;
    std::vector<int> parameters;
    std::uint64_t bits = 0;      // estimated
};

// `residual` holds the block's samples after the `warmup` ones.
RicePlan planRice(const std::vector<std::int64_t>& residual, int blockSize, int warmup)
{
    int maxOrder = 0;
    while (maxOrder < MaxPartitionOrder && blockSize % (2 << maxOrder) == 0 && (blockSize >> (maxOrder + 1)) > warmup)
        ++maxOrder;
    const int finest = 1 << maxOrder;
    std::vector<std::uint64_t> sums(std::size_t(finest), 0), counts(std::size_t(finest), 0);
    const int part = blockSize >> maxOrder;
    for (std::size_t i = 0; i < residual.size(); ++i) {
        const std::size_t at = std::size_t((int(i) + warmup) / part);
        sums[at] += fold(residual[i]);
        ++counts[at];
    }
    RicePlan best;
    best.bits = ~std::uint64_t(0);
    for (int order = maxOrder; order >= 0; --order) {
        RicePlan plan;
        plan.order = order;
        std::uint64_t bits = 0;
        int largest = 0;
        for (std::size_t i = 0; i < sums.size(); ++i) {
            const std::uint64_t n = counts[i], sum = sums[i];
            int k = 0;
            if (n > 0 && sum > n) k = std::min(30, int(std::bit_width(sum / n)) - 1);
            std::uint64_t cost = n * std::uint64_t(k + 1) + (sum >> k);
            if (k < 30) {
                const std::uint64_t up = n * std::uint64_t(k + 2) + (sum >> (k + 1));
                if (up < cost) { cost = up; ++k; }
            }
            plan.parameters.push_back(k);
            largest = std::max(largest, k);
            bits += cost;
        }
        plan.method = largest > 14 ? 1 : 0;
        plan.bits = bits + 6 + std::uint64_t(plan.parameters.size()) * (plan.method ? 5 : 4);
        if (plan.bits < best.bits) best = plan;
        if (order > 0) {   // merge neighbours for the next coarser order
            std::vector<std::uint64_t> s(sums.size() / 2), c(counts.size() / 2);
            for (std::size_t i = 0; i < s.size(); ++i) { s[i] = sums[2 * i] + sums[2 * i + 1]; c[i] = counts[2 * i] + counts[2 * i + 1]; }
            sums = std::move(s);
            counts = std::move(c);
        }
    }
    return best;
}

void writeRice(BitWriter& out, const RicePlan& plan, const std::vector<std::int64_t>& residual, int blockSize, int warmup)
{
    out.put(std::uint64_t(plan.method), 2);
    out.put(std::uint64_t(plan.order), 4);
    const int parts = 1 << plan.order;
    std::size_t at = 0;
    for (int p = 0; p < parts; ++p) {
        const int k = plan.parameters[std::size_t(p)];
        out.put(std::uint64_t(k), plan.method ? 5 : 4);
        const int n = (blockSize >> plan.order) - (p == 0 ? warmup : 0);
        for (int i = 0; i < n; ++i, ++at) {
            const std::uint64_t u = fold(residual[at]);
            out.zeros(u >> k);
            out.put(1, 1);
            out.put(u, k);
        }
    }
}

enum class Kind { Constant, Verbatim, Fixed, Lpc };

struct SubframePlan {
    Kind kind = Kind::Verbatim;
    int order = 0;
    int shift = 0;
    std::array<std::int32_t, MaxLpcOrder> coefficients{};
    std::vector<std::int64_t> residual;
    RicePlan rice;
    std::uint64_t bits = 0;
};

bool fitsResidual(const std::vector<std::int64_t>& r)
{
    for (const auto v : r) if (v > 0x3FFFFFFF || v < -0x40000000) return false;   // Rice-safe, within 31 bits
    return true;
}

std::vector<std::int64_t> fixedResidual(const std::vector<std::int64_t>& x, int order)
{
    std::vector<std::int64_t> r;
    r.reserve(x.size());
    for (std::size_t i = std::size_t(order); i < x.size(); ++i) {
        switch (order) {
        case 0: r.push_back(x[i]); break;
        case 1: r.push_back(x[i] - x[i - 1]); break;
        case 2: r.push_back(x[i] - 2 * x[i - 1] + x[i - 2]); break;
        case 3: r.push_back(x[i] - 3 * x[i - 1] + 3 * x[i - 2] - x[i - 3]); break;
        default: r.push_back(x[i] - 4 * x[i - 1] + 6 * x[i - 2] - 4 * x[i - 3] + x[i - 4]); break;
        }
    }
    return r;
}

// Predictors x[n] ~ sum a[j] * x[n - 1 - j] for every order 1..MaxLpcOrder (Levinson-Durbin on a
// Tukey-windowed copy). Empty for silence.
std::vector<std::vector<double>> lpcPredictors(const std::vector<std::int64_t>& x, int maxOrder)
{
    const std::size_t n = x.size();
    std::vector<double> w(n);
    const double taper = 0.25 * double(n - 1);   // Tukey, half the block tapered
    for (std::size_t i = 0; i < n; ++i) {
        double g = 1.0;
        if (double(i) < taper) g = 0.5 * (1.0 - std::cos(std::numbers::pi * double(i) / taper));
        else if (double(n - 1 - i) < taper) g = 0.5 * (1.0 - std::cos(std::numbers::pi * double(n - 1 - i) / taper));
        w[i] = double(x[i]) * g;
    }
    std::array<double, MaxLpcOrder + 1> r{};
    for (int lag = 0; lag <= maxOrder; ++lag) {
        double s = 0.0;
        for (std::size_t i = std::size_t(lag); i < n; ++i) s += w[i] * w[i - std::size_t(lag)];
        r[std::size_t(lag)] = s;
    }
    std::vector<std::vector<double>> out;
    if (!(r[0] > 0.0)) return out;
    r[0] *= 1.0 + 1e-9;   // a little noise floor keeps the recursion stable
    std::vector<double> a;
    double error = r[0];
    for (int m = 1; m <= maxOrder; ++m) {
        double acc = r[std::size_t(m)];
        for (int j = 1; j < m; ++j) acc -= a[std::size_t(j - 1)] * r[std::size_t(m - j)];
        const double k = acc / error;
        std::vector<double> next(static_cast<std::size_t>(m), 0.0);
        for (int j = 1; j < m; ++j) next[std::size_t(j - 1)] = a[std::size_t(j - 1)] - k * a[std::size_t(m - j - 1)];
        next[std::size_t(m - 1)] = k;
        a = std::move(next);
        error *= 1.0 - k * k;
        out.push_back(a);
        if (!(error > 0.0)) break;
    }
    return out;
}

bool lpcPlan(const std::vector<std::int64_t>& x, const std::vector<double>& a, SubframePlan& plan)
{
    const int order = int(a.size());
    double largest = 0.0;
    for (const double c : a) {
        if (!std::isfinite(c)) return false;
        largest = std::max(largest, std::abs(c));
    }
    if (!(largest > 0.0)) return false;
    int exponent = 0;
    std::frexp(largest, &exponent);                 // largest < 2^exponent
    const int shift = std::min(15, (LpcPrecision - 1) - exponent);
    if (shift < 0) return false;
    const std::int32_t qmax = (1 << (LpcPrecision - 1)) - 1, qmin = -(1 << (LpcPrecision - 1));
    double carried = 0.0;
    for (int j = 0; j < order; ++j) {
        carried += a[std::size_t(j)] * double(1 << shift);
        const auto q = std::clamp<std::int64_t>(std::llround(carried), qmin, qmax);
        plan.coefficients[std::size_t(j)] = std::int32_t(q);
        carried -= double(q);
    }
    plan.residual.clear();
    plan.residual.reserve(x.size());
    for (std::size_t i = std::size_t(order); i < x.size(); ++i) {
        std::int64_t sum = 0;
        for (int j = 0; j < order; ++j) sum += std::int64_t(plan.coefficients[std::size_t(j)]) * x[i - 1 - std::size_t(j)];
        plan.residual.push_back(x[i] - (sum >> shift));
    }
    if (!fitsResidual(plan.residual)) return false;
    plan.kind = Kind::Lpc;
    plan.order = order;
    plan.shift = shift;
    return true;
}

SubframePlan planSubframe(const std::vector<std::int64_t>& x, int bps)
{
    const int n = int(x.size());
    SubframePlan best;
    best.kind = Kind::Verbatim;
    best.bits = 8 + std::uint64_t(n) * std::uint64_t(bps);
    if (std::all_of(x.begin(), x.end(), [&](std::int64_t v) { return v == x.front(); })) {
        best.kind = Kind::Constant;
        best.bits = 8 + std::uint64_t(bps);
        return best;
    }
    const auto consider = [&](SubframePlan&& plan) {
        plan.rice = planRice(plan.residual, n, plan.order);
        plan.bits = 8 + std::uint64_t(plan.order) * std::uint64_t(bps) + plan.rice.bits;
        if (plan.kind == Kind::Lpc) plan.bits += 4 + 5 + std::uint64_t(plan.order) * LpcPrecision;
        if (plan.bits < best.bits) best = std::move(plan);
    };
    for (int order = 0; order <= 4 && order < n; ++order) {
        SubframePlan plan;
        plan.kind = Kind::Fixed;
        plan.order = order;
        plan.residual = fixedResidual(x, order);
        if (fitsResidual(plan.residual)) consider(std::move(plan));
    }
    if (n > 4 * MaxLpcOrder) {
        const auto predictors = lpcPredictors(x, MaxLpcOrder);
        for (const auto& a : predictors) {
            SubframePlan plan;
            if (lpcPlan(x, a, plan)) consider(std::move(plan));
        }
    }
    return best;
}

void writeSubframe(BitWriter& out, const SubframePlan& plan, const std::vector<std::int64_t>& x, int bps)
{
    out.put(0, 1);
    switch (plan.kind) {
    case Kind::Constant:
        out.put(0, 6); out.put(0, 1);
        out.putSigned(x.front(), bps);
        return;
    case Kind::Verbatim:
        out.put(1, 6); out.put(0, 1);
        for (const auto v : x) out.putSigned(v, bps);
        return;
    case Kind::Fixed:
        out.put(std::uint64_t(8 | plan.order), 6); out.put(0, 1);
        for (int i = 0; i < plan.order; ++i) out.putSigned(x[std::size_t(i)], bps);
        break;
    case Kind::Lpc:
        out.put(std::uint64_t(32 | (plan.order - 1)), 6); out.put(0, 1);
        for (int i = 0; i < plan.order; ++i) out.putSigned(x[std::size_t(i)], bps);
        out.put(LpcPrecision - 1, 4);
        out.putSigned(plan.shift, 5);
        for (int j = 0; j < plan.order; ++j) out.putSigned(plan.coefficients[std::size_t(j)], LpcPrecision);
        break;
    }
    writeRice(out, plan.rice, plan.residual, int(x.size()), plan.order);
}

void putUtf8(BitWriter& out, std::uint32_t v)
{
    if (v < 0x80) { out.put(v, 8); return; }
    int extra = v < 0x800 ? 1 : v < 0x10000 ? 2 : v < 0x200000 ? 3 : v < 0x4000000 ? 4 : 5;
    const std::uint32_t lead = (0xFF00u >> (extra + 1)) & 0xFF;
    out.put(lead | (v >> (6 * extra)), 8);
    for (int i = extra - 1; i >= 0; --i) out.put(0x80 | ((v >> (6 * i)) & 0x3F), 8);
}

std::vector<std::uint8_t> encodeFrame(const std::vector<std::vector<std::int32_t>>& samples, std::size_t start,
                                      int n, int bits, std::uint32_t frameNumber)
{
    const int channels = int(samples.size());
    std::vector<std::vector<std::int64_t>> x(static_cast<std::size_t>(channels), std::vector<std::int64_t>(static_cast<std::size_t>(n)));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < n; ++i) x[std::size_t(c)][std::size_t(i)] = samples[std::size_t(c)][start + std::size_t(i)];

    int assignment = channels - 1;
    std::vector<std::pair<const std::vector<std::int64_t>*, int>> chosen;   // signal, its bits
    std::vector<SubframePlan> plans;
    std::vector<std::int64_t> side, mid;
    if (channels == 2) {
        side.resize(std::size_t(n));
        mid.resize(std::size_t(n));
        for (std::size_t i = 0; i < std::size_t(n); ++i) {
            side[i] = x[0][i] - x[1][i];
            mid[i] = (x[0][i] + x[1][i]) >> 1;
        }
        auto left = planSubframe(x[0], bits), right = planSubframe(x[1], bits);
        auto s = planSubframe(side, bits + 1), m = planSubframe(mid, bits);
        const std::array<std::uint64_t, 4> cost{left.bits + right.bits, left.bits + s.bits, s.bits + right.bits, m.bits + s.bits};
        const auto pick = int(std::min_element(cost.begin(), cost.end()) - cost.begin());
        if (pick == 0) { assignment = 1; plans = {std::move(left), std::move(right)}; chosen = {{&x[0], bits}, {&x[1], bits}}; }
        else if (pick == 1) { assignment = 8; plans = {std::move(left), std::move(s)}; chosen = {{&x[0], bits}, {&side, bits + 1}}; }
        else if (pick == 2) { assignment = 9; plans = {std::move(s), std::move(right)}; chosen = {{&side, bits + 1}, {&x[1], bits}}; }
        else { assignment = 10; plans = {std::move(m), std::move(s)}; chosen = {{&mid, bits}, {&side, bits + 1}}; }
    } else {
        plans.push_back(planSubframe(x[0], bits));
        chosen = {{&x[0], bits}};
    }

    BitWriter out;
    out.put(0xFFF8, 16);
    out.put(n == BlockSize ? 12 : 7, 4);
    out.put(0, 4);                                   // the rate is in STREAMINFO
    out.put(std::uint64_t(assignment), 4);
    out.put(bits == 16 ? 4 : 6, 3);
    out.put(0, 1);
    putUtf8(out, frameNumber);
    if (n != BlockSize) out.put(std::uint64_t(n - 1), 16);
    out.put(crc8(out.bytes().data(), out.bytes().size()), 8);
    for (std::size_t c = 0; c < plans.size(); ++c) writeSubframe(out, plans[c], *chosen[c].first, chosen[c].second);
    out.align();
    const auto crc = crc16(out.bytes().data(), out.bytes().size());
    out.put(crc, 16);
    return out.bytes();
}

} // namespace

std::vector<std::uint8_t> encodeFlac(const std::vector<std::vector<std::int32_t>>& samples, double sampleRate, int bits)
{
    if (samples.empty() || samples.size() > 2) throw std::runtime_error("A FLAC export needs one or two channels.");
    if (bits != 16 && bits != 24) throw std::runtime_error("FLAC export is 16- or 24-bit.");
    const std::size_t frames = samples.front().size();
    for (const auto& c : samples) if (c.size() != frames) throw std::runtime_error("Channels of different lengths.");
    if (!std::isfinite(sampleRate) || sampleRate < 1000 || sampleRate > 655350) throw std::runtime_error("Unsupported sample rate.");
    const std::int32_t lo = -(1 << (bits - 1)), hi = (1 << (bits - 1)) - 1;
    for (const auto& c : samples)
        for (const auto v : c) if (v < lo || v > hi) throw std::runtime_error("A sample is out of range.");

    Md5 md5;
    const int bytesPerSample = bits / 8;
    std::vector<std::uint8_t> interleaved;
    std::vector<std::uint8_t> body;
    std::uint32_t minFrame = 0xFFFFFF, maxFrame = 0, frameNumber = 0;
    for (std::size_t start = 0; start < frames; start += BlockSize, ++frameNumber) {
        const int n = int(std::min<std::size_t>(BlockSize, frames - start));
        interleaved.clear();
        for (int i = 0; i < n; ++i)
            for (const auto& c : samples) {
                const auto v = std::uint32_t(c[start + std::size_t(i)]);
                for (int b = 0; b < bytesPerSample; ++b) interleaved.push_back(std::uint8_t(v >> (8 * b)));
            }
        md5.add(interleaved);
        const auto frame = encodeFrame(samples, start, n, bits, frameNumber);
        minFrame = std::min(minFrame, std::uint32_t(frame.size()));
        maxFrame = std::max(maxFrame, std::uint32_t(frame.size()));
        body.insert(body.end(), frame.begin(), frame.end());
    }
    if (frames == 0) minFrame = 0;
    const auto digest = md5.finish();

    BitWriter head;
    for (const char ch : {'f', 'L', 'a', 'C'}) head.put(std::uint8_t(ch), 8);
    head.put(1, 1);                                  // the last metadata block
    head.put(0, 7);                                  // STREAMINFO
    head.put(34, 24);
    const int smallest = frames >= std::size_t(BlockSize) ? BlockSize : std::max<int>(16, int(frames));
    head.put(std::uint64_t(smallest), 16);
    head.put(std::uint64_t(std::max(smallest, frames >= std::size_t(BlockSize) ? BlockSize : smallest)), 16);
    head.put(minFrame, 24);
    head.put(maxFrame, 24);
    head.put(std::uint64_t(std::lround(sampleRate)), 20);
    head.put(std::uint64_t(samples.size() - 1), 3);
    head.put(std::uint64_t(bits - 1), 5);
    head.put(std::uint64_t(frames), 36);
    for (const auto b : digest) head.put(b, 8);

    auto out = head.bytes();
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

void writeFlac(const std::string& path, const std::vector<std::vector<float>>& channels, double sampleRate, int bits,
               std::uint32_t ditherSeed)
{
    if (channels.empty() || channels.size() > 2) throw std::runtime_error("A FLAC export needs one or two channels.");
    const auto bytes = encodeFlac(toIntegers(channels, bits, ditherSeed), sampleRate, bits);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) throw std::runtime_error("Cannot write " + path + ".");
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    file.flush();
    if (!file) throw std::runtime_error("Writing " + path + " failed; check the disk space.");
}

} // namespace audiofile
