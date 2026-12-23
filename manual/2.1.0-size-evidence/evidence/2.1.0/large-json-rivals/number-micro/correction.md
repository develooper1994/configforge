The initial cached-power scratch run used an overly strong 2^127
upper bound. A normalized power multiplied by a 19-digit significand
can occupy all 128 bits. The old binade check could shift by the full
width and the old extreme subnormal cutoff used the same incorrect
bound. The [corrected implementation and remeasurement](README.md)
supersede those numeric correctness and timing claims. Historical raw
samples are preserved. No released or main-branch code used the trial.
