#pragma once
// Stereo upmixer core: 2.1, 5.1 and 7.1 ("focused") modes. Pure C++ (no foobar2000 / Windows dependencies).
//
// Signal flow
//   LFE   : (L+R)/2 -> 4th-order Linkwitz-Riley low-pass -> delay of N samples  (identical to the 2.1 DSP, only time-aligned)
//   Main  : [optional LR4 high-pass on L/R] -> STFT -> per-bin direct/ambience separation -> FL FR C SL SR BL BR
//   Rears get an additional time-domain delay.
// Modes:  2.1 : FL FR LFE (optionally padded to a 5.1 layout)  - no STFT, zero latency, identical to the original 2.1 DSP
//         5.1 : FL FR C LFE BL BR      - all surround ambience goes to the BL/BR pair
//         7.1 : FL FR C LFE BL BR SL SR - ambience shared between sides and rears
// 5.1 / 7.1 latency: N samples (the LFE is delayed to match).
#include <vector>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace stereo_upmixer {

template<class T> inline T vmax(T a, T b) { return a < b ? b : a; }
template<class T> inline T vmin(T a, T b) { return b < a ? b : a; }

constexpr int N = 2048;          // FFT size
constexpr int HOP = N / 4;       // 75 % overlap
constexpr int HALF = N / 2;
constexpr double PI = 3.14159265358979323846;

struct params {
	float frontDb = 0, centerDb = 0, sideDb = 0, rearDb = 0, lfeDb = 0;
	float crossHz = 100;         // LFE low-pass / optional L-R high-pass
	float focus = 50;            // % : how strictly "direct" is defined (higher = more goes to surrounds)
	float surroundAmt = 60;      // % : maximum share of ambience moved to side/rear
	float centerFocus = 50;      // % : how much centered direct sound moves from front to center
	float lowCutHz = 200;        // surrounds receive nothing well below this
	float highCutHz = 7000;      // ... and nothing well above this
	float rearShare = 50;        // % of surround ambience sent to rears (rest to sides)
	float rearDelayMs = 12;
	float separation = 50;       // % : 7.1 only. How different the rears are from the sides (0 = same ambience, shared by share)
	bool  highpass = false;      // high-pass L/R at the crossover
	int   mode = 2;              // 0 = 2.1, 1 = 5.1, 2 = 7.1
	float bassFeed = 0;          // % : also mix the low-passed LFE signal into the center channel (0 = off)
	bool  pad51 = false;         // 2.1 mode only: output a 5.1 layout with silent C/BL/BR
};

// Soft limiter for the LFE output: linear up to 0.6, then a smooth tanh knee that never exceeds 0.98.
// Lets the LFE gain go far above what would hard-clip (a bass shaker just sees a louder, denser bass).
inline double lfe_limit(double x) {
	const double k = 0.6, c = 0.98, a = std::fabs(x);
	if (a <= k) return x;
	const double y = k + (c - k) * std::tanh((a - k) / (c - k));
	return x < 0 ? -y : y;
}

struct biquad {
	double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
	void setup(double fc, double fs, bool highpass) {   // Butterworth Q=1/sqrt2; two in series = Linkwitz-Riley 4th order
		const double w0 = 2.0 * PI * fc / fs, c = std::cos(w0);
		const double alpha = std::sin(w0) / (2.0 * 0.70710678118654752);
		const double a0 = 1.0 + alpha;
		if (highpass) { b0 = (1.0 + c) * 0.5 / a0; b1 = -(1.0 + c) / a0; }
		else          { b0 = (1.0 - c) * 0.5 / a0; b1 =  (1.0 - c) / a0; }
		b2 = b0; a1 = -2.0 * c / a0; a2 = (1.0 - alpha) / a0;
	}
	double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
	void reset() { z1 = z2 = 0; }
};

class fft_plan {
public:
	fft_plan() : rev_(N), cr_(N / 2), ci_(N / 2) {
		int bits = 0; while ((1 << bits) < N) ++bits;
		for (unsigned i = 0; i < (unsigned)N; ++i) {
			unsigned r = 0; for (int b = 0; b < bits; ++b) if (i & (1u << b)) r |= 1u << (bits - 1 - b);
			rev_[i] = r;
		}
		for (int i = 0; i < N / 2; ++i) { const double a = -2.0 * PI * i / N; cr_[i] = std::cos(a); ci_[i] = std::sin(a); }
	}
	// In-place complex FFT. Inverse is unnormalised (result is N times the signal).
	void run(double * re, double * im, bool inverse) const {
		for (unsigned i = 0; i < (unsigned)N; ++i) { const unsigned j = rev_[i]; if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
		for (int len = 2; len <= N; len <<= 1) {
			const int half = len / 2, step = N / len;
			for (int i = 0; i < N; i += len) for (int k = 0; k < half; ++k) {
				const double wr = cr_[k * step], wi = inverse ? -ci_[k * step] : ci_[k * step];
				const int a = i + k, b = a + half;
				const double xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
				re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
			}
		}
	}
private:
	std::vector<unsigned> rev_; std::vector<double> cr_, ci_;
};

class fifo {
public:
	fifo() : b_(4096) {}
	void clear() { r_ = w_ = c_ = 0; }
	void push(double x) { b_[w_] = x; w_ = (w_ + 1) & 4095; ++c_; }
	double pop() { if (!c_) return 0; const double x = b_[r_]; r_ = (r_ + 1) & 4095; --c_; return x; }
private:
	std::vector<double> b_; size_t r_ = 0, w_ = 0, c_ = 0;
};

class core {
public:
	int out_channels() const { return mode_ == 0 ? (P_.pad51 ? 6 : 3) : (mode_ == 1 ? 6 : 8); }
	int latency_samples() const { return mode_ == 0 ? 0 : N; }

	// Full (re)configuration: applies the parameters and clears all audio state.
	void configure(const params & p, double fs) { apply(p, fs); reset(); configured_ = true; }

	// Live update from a running plug-in: keeps the audio state unless the change needs it
	// (sample rate, mode, 5.1-padding or rear delay length).
	void update(const params & p, double fs) {
		const int newMode = p.mode < 0 ? 0 : (p.mode > 2 ? 2 : p.mode);
		const int newRdl = (int)std::lround(clampd(p.rearDelayMs, 0, 100) * fs / 1000.0);
		if (!configured_ || fs != fs_ || newMode != mode_ || newRdl != rdl_ || p.pad51 != P_.pad51) { configure(p, fs); return; }
		apply(p, fs);
	}

	bool configured() const { return configured_; }

private:
	void apply(const params & p, double fs) {
		P_ = p; fs_ = fs;
		mode_ = p.mode < 0 ? 0 : (p.mode > 2 ? 2 : p.mode);
		gF_ = db(p.frontDb); gC_ = db(p.centerDb); gS_ = db(p.sideDb); gR_ = db(p.rearDb); gL_ = db(p.lfeDb); bf_ = p.bassFeed > 0 ? p.bassFeed * 0.01 : 0.0;
		pExp_ = 0.5 + 2.5 * clampd(p.focus, 0, 100) / 100.0;
		amount_ = clampd(p.surroundAmt, 0, 100) / 100.0;
		cFocus_ = clampd(p.centerFocus, 0, 100) / 100.0;
		share_ = mode_ == 1 ? 1.0 : clampd(p.rearShare, 0, 100) / 100.0;   // 5.1: everything to the back pair
		sep_ = mode_ == 2 ? clampd(p.separation, 0, 100) / 100.0 : 0.0;     // only meaningful with separate side and rear pairs
		{ const double phi = sep_ * (PI / 4.0) * 0.8; cphi_ = std::cos(phi); sphi_ = std::sin(phi); }
		const double fc = clampd(p.crossHz, 10, fs * 0.45);
		for (auto & f : lp_) f.setup(fc, fs, false);
		for (auto & c : hp_) for (auto & f : c) f.setup(fc, fs, true);
		rdl_ = (int)std::lround(clampd(p.rearDelayMs, 0, 100) * fs / 1000.0);
		for (auto & d : rearBuf_) if ((int)d.size() != vmax<int>(rdl_, 1)) d.assign((size_t)vmax<int>(rdl_, 1), 0.0);
		const double lo = vmax<double>(1.0, (double)p.lowCutHz), hi = vmax<double>(1.0, (double)p.highCutHz);
		band_.assign(HALF + 1, 0.0);
		for (int k = 0; k <= HALF; ++k) {
			const double f = k * fs / N, x1 = f / lo, x2 = f / hi;
			const double x1_4 = x1 * x1 * x1 * x1, x2_4 = x2 * x2 * x2 * x2;
			band_[k] = (x1_4 / (1.0 + x1_4)) * (1.0 / (1.0 + x2_4));
		}
		tilt_.assign(HALF + 1, -0.5);   // -0.5 (lows/low mids -> sides) .. +0.5 (highs -> rears), centred at 1.5 kHz
		for (int k = 1; k <= HALF; ++k) { const double t = 0.25 * std::log2((k * fs / N) / 1500.0); tilt_[k] = t < -0.5 ? -0.5 : (t > 0.5 ? 0.5 : t); }
		if ((int)win_.size() != N) {
			win_.resize(N);
			for (int n = 0; n < N; ++n) win_[n] = std::sqrt(0.5 * (1.0 - std::cos(2.0 * PI * n / N)));   // sqrt of periodic Hann
		}
	}

public:

	void reset() {
		for (auto & f : lp_) f.reset();
		for (auto & c : hp_) for (auto & f : c) f.reset();
		for (auto & r : inRing_) r.assign(N, 0.0);
		for (auto & a : acc_) a.assign(N, 0.0);
		for (auto & q : outq_) { q.clear(); for (int i = 0; i < HOP; ++i) q.push(0.0); }   // prefill: makes the latency exactly N
		lfeDelay_.assign(N, 0.0);
		for (auto & d : rearBuf_) std::fill(d.begin(), d.end(), 0.0);
		for (auto * s : { &PL_, &PR_, &Cr_, &Ci_ }) s->assign(HALF + 1, 0.0);
		inPos_ = accPos_ = hopCnt_ = lfePos_ = rearPos_ = 0;
	}

	// in: n stereo frames (interleaved L,R). out: n 8-channel frames (FL FR C LFE BL BR SL SR).
	template<class T> void process(const T * in, size_t n, T * out) {
		if (mode_ == 0) { process21(in, n, out); return; }
		const int nch = mode_ == 1 ? 6 : 8;
		for (size_t i = 0; i < n; ++i) {
			double l = in[2 * i], r = in[2 * i + 1];

			// --- LFE: same filter chain as the 2.1 DSP, from the untouched input, delayed to match the STFT path ---
			const double lfe = lp_[1].run(lp_[0].run((l + r) * 0.5));
			const double lfeOut = lfeDelay_[lfePos_]; lfeDelay_[lfePos_] = lfe; if (++lfePos_ == N) lfePos_ = 0;

			if (P_.highpass) { l = hp_[0][1].run(hp_[0][0].run(l)); r = hp_[1][1].run(hp_[1][0].run(r)); }

			inRing_[0][inPos_] = l; inRing_[1][inPos_] = r; if (++inPos_ == N) inPos_ = 0;
			if (++hopCnt_ == HOP) { hopCnt_ = 0; frame(); }

			double ch[7];
			for (int c = 0; c < 7; ++c) ch[c] = outq_[c].pop();     // 0 FL, 1 FR, 2 C, 3 SL, 4 SR, 5 BL, 6 BR
			if (rdl_ > 0) {
				for (int j = 0; j < 2; ++j) { const double x = ch[5 + j]; ch[5 + j] = rearBuf_[j][rearPos_]; rearBuf_[j][rearPos_] = x; }
				if (++rearPos_ >= rdl_) rearPos_ = 0;
			}
			T * o = out + (size_t)nch * i;
			const double bass = lfe_limit(lfeOut * gL_);
			o[0] = (T)ch[0]; o[1] = (T)ch[1]; o[2] = (T)feed(ch[2], bass); o[3] = (T)bass;
			o[4] = (T)ch[5]; o[5] = (T)ch[6];
			if (nch == 8) { o[6] = (T)ch[3]; o[7] = (T)ch[4]; }
		}
	}

private:
	// BassFeed: add the (already limited) LFE signal to the CENTER channel, so a shaker on a centre/sub jack gets bass on both wires.
	// The sum goes through the soft limiter so it cannot clip. (2.1 without the 5.1 layout has no centre channel: no effect.)
	double feed(double x, double bass) const { return bf_ > 0 ? lfe_limit(x + bf_ * bass) : x; }

	// 2.1 mode: no STFT, no delay. FL/FR pass through (optionally high-passed), LFE = low-passed (L+R)/2.
	template<class T> void process21(const T * in, size_t n, T * out) {
		const bool pad = P_.pad51;
		for (size_t i = 0; i < n; ++i) {
			double l = in[2 * i], r = in[2 * i + 1];
			const double lfe = lfe_limit(lp_[1].run(lp_[0].run((l + r) * 0.5)) * gL_);
			const double fl = l * gF_, fr = r * gF_, z = feed(0.0, lfe);   // z: the (otherwise silent) centre slot of the 5.1 layout
			if (P_.highpass) { l = hp_[0][1].run(hp_[0][0].run(l)); r = hp_[1][1].run(hp_[1][0].run(r)); }
			if (!pad) { T * o = out + 3 * i; o[0] = (T)fl; o[1] = (T)fr; o[2] = (T)lfe; }
			else { T * o = out + 6 * i; o[0] = (T)fl; o[1] = (T)fr; o[2] = (T)z; o[3] = (T)lfe; o[4] = (T)0; o[5] = (T)0; }
		}
	}

	static double db(double v) { return std::pow(10.0, v / 20.0); }
	static double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

	void frame() {
		for (int i = 0; i < N; ++i) {
			const int idx = (inPos_ + i) % N;                        // oldest sample first
			zr_[i] = inRing_[0][idx] * win_[i]; zi_[i] = inRing_[1][idx] * win_[i];   // L in real part, R in imaginary part
		}
		fft_.run(zr_, zi_, false);

		const double a = 0.85, a1 = 1.0 - a;
		for (int k = 0; k <= HALF; ++k) {
			const int k2 = (N - k) & (N - 1);
			const double Lr = 0.5 * (zr_[k] + zr_[k2]), Li = 0.5 * (zi_[k] - zi_[k2]);
			const double Rr = 0.5 * (zi_[k] + zi_[k2]), Ri = -0.5 * (zr_[k] - zr_[k2]);

			PL_[k] = a * PL_[k] + a1 * (Lr * Lr + Li * Li);
			PR_[k] = a * PR_[k] + a1 * (Rr * Rr + Ri * Ri);
			Cr_[k] = a * Cr_[k] + a1 * (Lr * Rr + Li * Ri);          // L * conj(R)
			Ci_[k] = a * Ci_[k] + a1 * (Li * Rr - Lr * Ri);

			double gamma = 0, kappa = 0, bal = 0, oneSided = 0;
			const double pm = PL_[k] * PR_[k], pmax = vmax<double>(PL_[k], PR_[k]), pmin = vmin<double>(PL_[k], PR_[k]);
			if (pm > 1e-30) {
				const double den = std::sqrt(pm);
				gamma = vmin<double>(1.0, std::sqrt(Cr_[k] * Cr_[k] + Ci_[k] * Ci_[k]) / den);
				kappa = vmin<double>(1.0, vmax<double>(0.0, Cr_[k]) / den);
				bal = 2.0 * den / (PL_[k] + PR_[k]);
			}
			if (pmax > 1e-30) { const double u = 1.0 - std::sqrt(pmin / pmax); oneSided = u * u; }   // content in (almost) one channel only = directional, not ambience

			double m = vmax<double>(std::pow(gamma, pExp_), oneSided);   // direct fraction (amplitude)
			const double q = amount_ * band_[k] * (1.0 - m * m);      // share of power moved to side/rear
			const double keep = std::sqrt(vmax<double>(0.0, 1.0 - q));
			// rear fraction: the more diffuse and the higher in frequency, the more goes to the rears (scaled by the separation setting)
			double rf = share_ + sep_ * ((1.0 - gamma - 0.5) + 0.6 * tilt_[k]);
			rf = rf < 0.0 ? 0.0 : (rf > 1.0 ? 1.0 : rf);
			const double sSide = std::sqrt(q * (1.0 - rf)), sRear = std::sqrt(q * rf);

			// front remainder, then centre extraction (constant-power)
			const double Flr = Lr * keep, Fli = Li * keep, Frr = Rr * keep, Fri = Ri * keep;
			const double Mr = 0.5 * (Flr + Frr), Mi = 0.5 * (Fli + Fri);
			double wc = kappa * bal; wc *= wc;
			const double th = cFocus_ * wc * (PI / 2.0), ct = std::cos(th), st = std::sin(th);
			const double cs = 1.41421356237309505 * st, sub = 1.0 - ct;

			set(0, k, gF_ * (Flr - sub * Mr), gF_ * (Fli - sub * Mi));
			set(1, k, gF_ * (Frr - sub * Mr), gF_ * (Fri - sub * Mi));
			set(2, k, gC_ * cs * Mr, gC_ * cs * Mi);
			set(3, k, gS_ * sSide * Lr, gS_ * sSide * Li);
			set(4, k, gS_ * sSide * Rr, gS_ * sSide * Ri);
			// rears: cross-fed mix of the two ambience channels (BL = cos*L + sin*R, BR = cos*R - sin*L) so they differ from the sides
			set(5, k, gR_ * sRear * (cphi_ * Lr + sphi_ * Rr), gR_ * sRear * (cphi_ * Li + sphi_ * Ri));
			set(6, k, gR_ * sRear * (cphi_ * Rr - sphi_ * Lr), gR_ * sRear * (cphi_ * Ri - sphi_ * Li));
		}

		// inverse transforms: two real channels per complex IFFT
		const double scale = 1.0 / ((double)N * 2.0);   // 1/N for the IFFT, 1/2 for the overlap-add gain of sqrt-Hann^2 at 75 % overlap
		for (int pair = 0; pair < 4; ++pair) {
			const int ca = pair * 2, cb = ca + 1;
			const bool hasB = cb < 7;
			for (int k = 0; k <= HALF; ++k) {
				const double Ar = sr_[ca][k], Ai = si_[ca][k];
				const double Br = hasB ? sr_[cb][k] : 0.0, Bi = hasB ? si_[cb][k] : 0.0;
				zr_[k] = Ar - Bi; zi_[k] = Ai + Br;                       // A + iB
				if (k > 0 && k < HALF) { zr_[N - k] = Ar + Bi; zi_[N - k] = -Ai + Br; }   // conj(A) + i*conj(B)
			}
			fft_.run(zr_, zi_, true);
			for (int n = 0; n < N; ++n) {
				const int idx = (accPos_ + n) % N;
				acc_[ca][idx] += zr_[n] * win_[n] * scale;
				if (hasB) acc_[cb][idx] += zi_[n] * win_[n] * scale;
			}
		}
		for (int c = 0; c < 7; ++c) {
			for (int h = 0; h < HOP; ++h) { const int idx = (accPos_ + h) % N; outq_[c].push(acc_[c][idx]); acc_[c][idx] = 0.0; }
		}
		accPos_ = (accPos_ + HOP) % N;
	}
	void set(int c, int k, double re, double im) { sr_[c][k] = re; si_[c][k] = im; }

	params P_; double fs_ = 48000;
	double bf_ = 0, gF_ = 1, gC_ = 1, gS_ = 1, gR_ = 1, gL_ = 1, pExp_ = 1.75, amount_ = 0.6, cFocus_ = 0.5, share_ = 0.5, sep_ = 0.0, cphi_ = 1.0, sphi_ = 0.0;
	int mode_ = 2;
	bool configured_ = false;
	int rdl_ = 0, inPos_ = 0, accPos_ = 0, hopCnt_ = 0, lfePos_ = 0, rearPos_ = 0;
	biquad lp_[2], hp_[2][2];
	fft_plan fft_;
	std::vector<double> win_, band_, tilt_, lfeDelay_, rearBuf_[2], inRing_[2], acc_[7], PL_, PR_, Cr_, Ci_;
	fifo outq_[7];
	double zr_[N], zi_[N], sr_[7][HALF + 1], si_[7][HALF + 1];
};

} // namespace stereo_upmixer
