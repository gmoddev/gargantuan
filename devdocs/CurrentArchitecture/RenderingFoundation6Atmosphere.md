---
status: experimental
owner: rendering
related_code:
  - src/render/Atmosphere.cpp
  - src/render/sdl/SDLAtmosphere.hpp
  - src/render/passes/SkyPass.cpp
  - assets/shaders/atmosphere-lut.frag
  - assets/shaders/atmosphere.glsl
  - tests/AtmosphereGpuTests.cpp
---

# Rendering Foundation 6 atmospheric rendering

This implementation extends the SDL GPU renderer at frozen Terrain integration
source `9139dec79`. That source includes Renderer Foundation 5 and newer Terrain
material/publication contracts. It does not qualify the independent Terrain
campaign. The atmospheric implementation is experimental until the composed
candidate's native, pixel, motion and performance results are recorded.

## Model and composition

Lighting publishes bounded, immutable `RenderAtmosphereSettings`. SkyPass owns
one `SDLAtmosphere`; Runtime and EditorViewport consequently have independent
device resources and cache state. The renderer reads no Lighting Instance.
The existing sun direction points toward the sun, with world +Y up. The sky and
aerial perspective use that same direction and authored sun color. They undo
the direct-surface irradiance's elevation multiplier before atmospheric
attenuation; they do not change direct-light material semantics.

With atmosphere enabled and no effective authored Sky, a 128 by 64 RGBA16F
lookup stores scene-linear sky radiance. This is 65,536 logical texel bytes,
independent of output resolution. A curved 6,360 km ground sphere, a 100 km
atmospheric shell, wavelength-dependent Rayleigh extinction and an exponential
1.2 km Mie layer produce horizon coloration and solar elevation response.
Rayleigh uses an 8 km scale height. The phase functions are normalized Rayleigh
and Cornette-Shanks Mie; artistic density and coefficient multipliers preserve
the distinction between extinction and scattering. Numerical integration is
bounded to 8 through 32 view samples and eight sun-ray samples per view sample.
Quadratic interval placement concentrates both integrations near their origins,
where a thin Mie layer would otherwise be missed by coarse uniform steps. An
analytic zenith-column check (`integral(exp(-h/1.2), h=0..100)` in kilometres)
gives 1.2 km. At 8/16/24 samples, uniform midpoints produce
0.068/0.465/0.758 km, while the adopted quadratic midpoints produce
0.997/1.138/1.172 km. These are numerical-reference values, not measured GPU
costs or Engine-image qualification.
Earth intersections block solar scattering through the ground. This is a
single-scattering approximation, without ozone, clouds or multiple scattering.

The lookup uses longitude and a squared elevation coordinate to concentrate
vertical samples around the horizon. Longitude wraps; elevation clamps.
SkyPass reuses the existing first sky-face sampler slot for this lookup, so it
adds no sampler binding or full-resolution target. A separately evaluated
finite solar disc has derivative-based edge coverage and atmospheric
transmission, retaining HDR highlights for the later bloom pass.

The key contains atmospheric coefficients, solar direction/radiance, view sample
count and camera altitude. Altitude is clamped to sea level through 100 km and
quantized into five metre bins to avoid rebuilding for ordinary camera bob.
Camera rotation and horizontal translation do not invalidate the lookup.
The vertical quantization and fixed lookup resolution need motion review for
an application with rapid altitude/time changes. A changed key records one
lookup pass on the ordinary frame command buffer. It adds no submit, fence,
CPU readback, or CPU numerical integration. Cache identity commits only through
`OnFrameSubmitted`; an aborted frame retries preparation. SDL defers released
texture destruction until submitted uses complete.
Aborting also invalidates the previously active key: the Runtime may submit
partial recording to release an acquired swapchain image. An already-recorded
in-place lookup update can therefore execute despite the frame's failed
presentation. The next frame always rebuilds before trusting that target again,
including a return to the old authored settings. The direct resource fixture
submits such a changed-key recording, reads the overwritten HDR lookup, and
then requires exact old-radiance recovery and a fresh lookup build.

An effective authored Sky always wins the visible background and retires the
unused atmospheric lookup. Disabling atmosphere through authored or local
quality also retires that target and records no atmospheric lookup pass.
The lazy shader/pipeline/sampler cache can remain until renderer teardown.
Unsupported sampled RGBA16F targets or failed optional resources fall back to
the existing authored background, with bounded diagnostic logging and failure
counters. There is no error dialog or additional platform UI.

## Geometry and fog

`atmosphere.glsl` provides `ApplyAtmosphere`, consumed by the ordinary material
shader before legacy distance fog and before exposure/tone mapping. It applies
analytic wavelength-dependent extinction and single-scatter aerial perspective
over each camera-to-surface segment. It shares coefficients, sun direction and
phase functions with the sky, but uses a bounded air-mass approximation instead
of the curved sky integrator. This is useful depth separation, not an exact
solution matching every sky texel. It does not shadow local volumes, integrate
spotlights, or claim dynamic global illumination.

Independent exponential height fog integrates density along the finite
camera-to-surface segment. Density is measured in inverse world units at
`HeightFogBase`; `HeightFogFalloff` is inverse world units. Zero falloff gives
uniform exponential fog, and zero density skips the work. An endpoint form and
horizontal-ray series avoid division by zero, cancellation and downward-ray
overflow. Optical depth is bounded before exponentiation. It approaches the
existing authored FogColor. Local Fog Off can suppress this fog independently
of atmospheric scattering. Legacy linear distance fog keeps its prior meaning
and can intentionally be combined with height fog.

These paths are analytic fog and scattering. **Shadowed volumetric lighting is
not implemented.** A reduced-resolution froxel or ray-marched volume would need
depth-aware reconstruction, light/shadow injection, temporal stability work,
and additional bounded resources. There is no measured cost/quality result
that justifies adopting one in this implementation. The composed performance
assessment must preserve this unqualified disposition rather than calling
the analytic effect volumetric or treating source-level operation counts as
GPU timing.

## Reflections policy

The local Reflections gate bypasses global sky preprocessing by preparing the
existing IBL fallback, and removes local probe candidates before selection and
preprocessing. It retires the expensive global/probe environment targets. An
in-flight evicted probe remains owned until its nonblocking completion poll
allows normal retirement. Existing small valid fallback resources, the global
BRDF lookup and shader objects can remain; ordinary shader bindings therefore
stay valid. Visible authored sky rendering is independent of this local gate.

## Verification and instrumentation

`AtmosphereGpuTests.cpp` is a manual real-GPU fixture. It checks disabled target
and pass counts, actual sky pixel changes, day/sunset response, exact cached
pixels, authored sky precedence, restoration of disabled appearance, aborted
frame recovery and independent renderer ownership. A capture-directory argument
writes actual Runtime renderer PPM output from matched camera/geometry.
It does not fabricate promotional images. The test must be built and executed
on the composed runtime; passing shader compilation alone does not establish
these native checks.

The lane checked both changed/new fragment shaders with the repository's real
`glslc`, and checked its diff for whitespace errors. Native and GPU execution
are owned by the composed campaign qualification. Metrics distinguish lookup
builds, lookup passes, cache hits, live lookup texel bytes and failures.
`LastAtmospherePreparationNanoseconds` is a host recording clock, never isolated
GPU execution time. The pinned public SDL API does not provide native GPU
timestamp queries; full-frame fence and presentation time remain separate.

## Creator recipe

Start with atmosphere enabled, density/Rayleigh/Mie at one and anisotropy 0.8.
Use warm authored SunColor, modest cool Ambient and manual exposure. Leave
legacy FogEnabled false while tuning atmospheric depth. Add height fog with a
small inverse-world-unit density and a base near the valley floor; tune falloff
to keep high terrain clear. An authored Sky remains visible when one is present.
Atmosphere does not generate environment IBL; authored ambient and existing
Sky/probe lighting remain the creator's indirect-light controls. Atmospheric
density changes must not be used to conceal missing Terrain publications.
