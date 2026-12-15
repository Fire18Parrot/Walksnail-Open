#!/usr/bin/env python3
"""slotana.py FILE — does a receive-slot readout buffer hold samples or demodulated bits?

Reports, per interpretation (u8 / u16 / u32 / 8-bit I,Q pairs):
  zero fraction, distinct-value count, byte-autocorrelation at lag 1..4 (samples are smooth,
  soft bits are not), and the line-rate coherence for the AR8030's sample rates (11.2 and
  22.4 MS/s) — an analog FM video buffer shows a strong 15.734 kHz component.
"""
import sys
import numpy as np

FL = 15734.264


def line_coherence(x, fs):
    x = x.astype(np.float64)
    x = x - x.mean()
    if len(x) < 4096:
        return 0.0
    # fold at the line rate: variance of the folded profile / total variance
    ph = (np.arange(len(x)) / (fs / FL)) % 1.0
    b = (ph * 256).astype(np.int64) % 256
    acc = np.bincount(b, weights=x, minlength=256)
    cnt = np.maximum(np.bincount(b, minlength=256), 1)
    prof = acc / cnt
    return float(prof.var() / max(x.var(), 1e-9))


def describe(name, x):
    x = np.asarray(x)
    u = np.unique(x)
    s = x.astype(np.float64)
    s = s - s.mean()
    ac = [float(np.corrcoef(s[:-k], s[k:])[0, 1]) if len(s) > k + 16 and s.std() > 0 else 0.0
          for k in (1, 2, 4)]
    print('%-14s n=%d  zeros %.1f%%  distinct %d  autocorr(1,2,4) %s' %
          (name, len(x), 100 * (x == 0).mean(), len(u), ' '.join('%+.3f' % a for a in ac)))
    return ac


def main():
    fn = sys.argv[1]
    b = open(fn, 'rb').read()
    print('file %s: %d bytes' % (fn, len(b)))
    n = len(b) // 4 * 4
    u8 = np.frombuffer(b[:n], dtype=np.uint8)
    u16 = np.frombuffer(b[:n], dtype='<u2')
    u32 = np.frombuffer(b[:n], dtype='<u4')
    describe('u8', u8)
    describe('u16', u16)
    describe('u32', u32)
    iq8 = u8[:len(u8) // 2 * 2].reshape(-1, 2)
    describe('I (8b)', iq8[:, 0])
    describe('Q (8b)', iq8[:, 1])
    z = (iq8[:, 0].astype(np.int16) - 128) + 1j * (iq8[:, 1].astype(np.int16) - 128)
    print('I/Q magnitude mean %.1f sd %.1f, mean |angle step| %.3f' %
          (np.abs(z).mean(), np.abs(z).std(), np.abs(np.angle(z[1:] * np.conj(z[:-1]))).mean()))
    for fs in (11.2e6, 22.4e6, 5.6e6, 44.8e6):
        print('  line coherence (I) at %.1f MS/s: %.4f' % (fs / 1e6, line_coherence(iq8[:, 0], fs)))
    # any obvious periodicity in the whole buffer
    sp = np.abs(np.fft.rfft(u8[:65536].astype(np.float64) - u8[:65536].mean()))
    k = int(np.argmax(sp[8:]))
    print('u8 strongest FFT bin (first 64 KiB): %d of 32768 (fraction %.5f)' % (k + 8, (k + 8) / 65536.0))


if __name__ == '__main__':
    main()
