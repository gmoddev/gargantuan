# Independent derivation record

These sources were authored solely from the supplied functional and mathematical requirements. No existing implementation, repository file, history, retained provenance, upstream source, external lookup, or imported executable was inspected or executed. The public header names and enum names were supplied as a contract; the header itself was not read. This record describes source isolation and mathematical reasoning, not formal legal clean-room certification.

## Easing construction

Let t denote normalized time. Raw map evaluators apply no clamping or endpoint correction. The exported nested map contains eleven styles and three directions. The supervisor subsequently clarified a public-wrapper compatibility requirement without supplying implementation source: CalculateAlpha returns its input immediately when that input equals zero or one, before either enum lookup. Consequently exact endpoints also pass through when enum values are unsupported. At other inputs, checked map access rejects unsupported enums; no other clamping is applied. The declaration supplying default arguments remains in the existing public header.

For polynomial motion, choose In(t) = t^n for n = 1, 2, 3, 4, 5. Sine Out(t) = sin(pi*t/2) follows a quarter-turn projection. Circular Out(t) = sqrt(1-(t-1)^2) solves the upper unit circle centered at (1,0). These independently determine their reflected In variants.

Ten octaves of exponential growth over unit time gives In(t) = 2^(10*(t-1)); its reflected Out is 1-2^(-10*t). Raw In(0) = 1/1024 and raw Out(1) = 1023/1024 are intentional. Direct map evaluation preserves these values; the public wrapper applies its separately required exact endpoint behavior.

Back starts from a cubic a*t^3+b*t^2. Its zero initial slope, zero initial value, and final value one require a+b=1. Choosing b=-s produces (s+1)*t^3-s*t^2, with s=1.70158. It initially moves below zero after its stationary start; mathematically its initial derivative is zero and its initial acceleration is negative. InOut uses the specified stronger shape s*1.525 on each half.

For Bounce Out, interpret one minus progress as height above the landing plane. The first impact occurs at 4/11. Starting at height one with zero velocity fixes the curvature k=(11/4)^2=121/16. Restitution 1/2 halves flight speed after each impact, hence halves each successive rebound duration and quarters its height. The rebound intervals are [4/11,8/11], [8/11,10/11], [10/11,1]. Their midpoint times are 6/11, 9/11, and 21/22; heights are 1/4, 1/16, and 1/64. Each progress arc is therefore 1-h+k*(t-center)^2. The initial arc has center zero and height one. These intervals and centers were derived from contacts and restitution rather than transcribed from piecewise source.

Elastic Out models displacement from the destination as -2^(-10*t)*cos(omega*t). Initial displacement -1 fixes the cosine phase. The supplied angular frequency is omega=20*pi/3. Thus Out(0)=0 and Out(1)=1+1/2048, since cos(20*pi/3)=-1/2. The unsnapped terminal overshoot is intentional.

For a chosen Out curve, In(t)=1-Out(1-t). Joining the two gives InOut(t)=In(2*t)/2 for t<1/2, and (1+Out(2*t-1))/2 otherwise. Back uses its separately specified shape coefficient when joining. Polynomial and exponential implementations retain direct In expressions for numerical clarity.

## Divider and configuration

The divider uses U+2500. Unlabeled output repeats it for the requested length (default 60). The supervisor subsequently clarified the consumer compatibility requirement without supplying implementation source: for a label with byte length b, the left count is floor((length-b-2)/2), and the right count is left+(b modulo 2), surrounding the label with one space each. These counts equal centered floor/ceil padding for even lengths but deliberately retain the specified different behavior for odd lengths. The entire result is passed to the callable returned by richterm.combine(brightRed, dim), using the separately supplied dependency contract. No Unicode width adjustment, validation, clamping, or string.rep error interception is introduced. An empty string remains a present label under Luau truth rules and follows the same padding formula.

The six-line configuration directly returns the requested luau language mode and wildcard lint setting.

## Validation status

Supervisor integration compiled against the real Engine header and passed the
mathematical checks, 135,201 baseline/candidate samples (maximum absolute error
2.38419e-7), and reflected Tween consumers for all 33 style/direction pairs.
The bounded nine-pair scalar benchmark had median baseline 11.0012 ns and
candidate 10.5979 ns. This is a scalar diagnostic, not a general Engine
performance claim. Existing Tween lifecycle, authority and shutdown tests passed.
Frozen Engine objects were reused with affected translation units recompiled.
The first comparison exposed an omitted exact-endpoint wrapper requirement,
corrected by the isolated lane without receiving imported source. No fetched
third-party source was supplied to that lane; baseline execution occurred only
in supervisor qualification. The following paragraph records the lane's original
unexecuted-test delivery, rather than the subsequent integration status.

EasingCurvesTests.cpp supplies mathematical reference checks, contact/apex continuity checks, raw endpoint compatibility checks, reflection and symmetry properties, no-clamping samples, map coverage, and unsupported-enum exceptions away from endpoints. It separately checks exact public zero/one endpoints across all 33 map combinations and bypass of invalid enums at those endpoints. Comparisons between raw map evaluation and the wrapper exclude exact zero and one. It uses exceptions and stderr rather than GUI assertions. Tests were authored but not executed in this isolation lane; the integrating supervisor must compile against the actual header and run them. No engine file was modified.
