// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Hash function
float hash(float p) {
    p = fract(p * 0.3183099 + 0.1);
    p *= p + 17.0;
    return fract(p * (p * p * 0.27 + 0.39));
}

vec3 hashedColor(int index) {
    float r = hash(float(index) * 0.1);
    float g = hash(float(index) * 0.2);
    float b = hash(float(index) * 0.3);
    return vec3(r, g, b);
}
