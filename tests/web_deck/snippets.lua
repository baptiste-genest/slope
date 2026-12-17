--- spot
return vec2(0.2 + 0.4*t:sinceKeyframe("moved"), 0.7)

--- wave
return function(x) return math.sin(2*x) end

--- helix
return function(s) return vec3(math.cos(s), 0.15*s - 1, math.sin(s)) end
