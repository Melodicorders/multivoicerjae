// Copyright 2026 Jae
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIVOICER_ENGINE_IN_ORDER_H_
#define MULTIVOICER_ENGINE_IN_ORDER_H_

namespace multivoicer {

// Returns `sum`. -ffast-math reorders a sum whenever the code around it
// changes, and with it the last bits of a pitch. A sum that passes through here
// stays in order.
inline float InOrder(float sum) {
  volatile float kept = sum;
  return kept;
}

}  // namespace multivoicer

#endif  // MULTIVOICER_ENGINE_IN_ORDER_H_
