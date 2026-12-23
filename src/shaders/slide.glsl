#pragma once
// Effects that follow the slides.
//
// They use the time of the slide and the keyframes, which every shader has.
//
//   #include <slide.glsl>
//
//   vec3 col = mix(before, after, fadeInAt("reveal", 0.5));
//   int  s   = stageAfter("build", 3);        // 0, 1, 2, 3 on the slides after it
//   col *= slideAlpha();                   // appears and disappears with the slide
//
// A shader with its own #version cannot use this file.

// within the current slide
// from 0 to 1 in the first `seconds` of the slide, then 1
float fadeIn(float seconds) {
    return clamp(from_action / max(seconds, 1e-4), 0.0, 1.0);
}
// Same as fadeIn, with a smooth start and end.
float fadeInSmooth(float seconds) {
    float t = fadeIn(seconds);
    return t * t * (3.0 - 2.0 * t);
}
// from 1 to 0 in the first `seconds` of the slide
float fadeOut(float seconds) { return 1.0 - fadeIn(seconds); }

// from 0 to 1 in `attack` seconds, then back to 0 in `release` seconds
float pulse(float attack, float release) {
    float up   = clamp(from_action / max(attack, 1e-4), 0.0, 1.0);
    float down = 1.0 - clamp((from_action - attack) / max(release, 1e-4), 0.0, 1.0);
    return up * down;
}

// relative to a keyframe
// 0 before the keyframe, then from 0 to 1 in `seconds`, and 1 on the next slides
float fadeInAt(int kf, float seconds) {
    return clamp(secondsSinceKeyframe(kf) / max(seconds, 1e-4), 0.0, 1.0);
}
// Same as fadeInAt, with a smooth start and end.
float fadeInAtSmooth(int kf, float seconds) {
    float t = fadeInAt(kf, seconds);
    return t * t * (3.0 - 2.0 * t);
}

// 0 before the keyframe, 1 from it, with a jump
float onceAt(int kf) { return afterKeyframe(kf) ? 1.0 : 0.0; }

// 1 between two keyframes, 0 elsewhere, with a jump
float betweenKeyframes(int from_kf, int to_kf) {
    return (afterKeyframe(from_kf) && beforeKeyframe(to_kf)) ? 1.0 : 0.0;
}

// number of slides since the keyframe, from 0 to `count`
int stageAfter(int kf, int count) {
    return clamp(slidesSinceKeyframe(kf), 0, count);
}

// Same as stageAfter, with a smooth change.
float stageAfterSmooth(int kf, int count, float seconds) {
    int n = slidesSinceKeyframe(kf);
    if (n > count) return float(count);   // the last stage does not play again
    float s = float(max(n, 0));
    float prev = max(s - 1.0, 0.0);
    return mix(prev, s, fadeInSmooth(seconds));
}

// across the whole talk
// Opacity during a slide change. Multiply the color by it.
float slideAlpha() {
    return clamp(transition_parameter, 0.0, 1.0);
}

// seconds since this shader appeared
float shaderTime() { return inner_time; }
