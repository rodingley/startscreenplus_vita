// How PAF and Sony's other modules take floats: in the FPU's registers. The
// SDK may be built to pass them in the ordinary ones (its "softfp" builds), and
// then every argument after the first float is one place off: SetMetaAlpha(1.0)
// had 1.0 where its Timer pointer goes, and crashed. So each type of a Sony
// function with a float among its arguments, or coming back, ends in this. Call
// through a plain cast: a template given such a type drops it (an error here).
// tests/calls checks every make that they do.
#pragma once
#define SONY_FLOATS __attribute__((pcs("aapcs-vfp")))
