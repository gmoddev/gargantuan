// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/physics/PhysicsBackend.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/WorldCoordinates.hpp"
#include "gargantuan/services/Workspace.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace gargantuan;

namespace {
	using D = glm::dvec3;
	using V = glm::vec3;

	void Require(bool Passed, const char *Message) {
		if (!Passed) throw std::runtime_error(Message);
	}

	struct Fixture {
		PhysicsWorld World;
		IPhysicsTranslation &Solver;

		explicit Fixture(V Gravity = V(0)) :
			World(PhysicsWorldConfig{.Gravity = Gravity}), Solver(*World.GetWorldTranslation()) {}

		PhysicsBodyId Add(D Point, V Size = V(1), bool Fixed = false, bool Bullet = false, bool Ball = false) {
			const auto Reference = WorldOrigin::Near(Point).value();
			const auto Local = Reference.ToLocal(Point).value();
			auto Id = Solver.CreateBodyIn(Reference, Local, {.Transform = CFrame(V(Local)),
				.Shape = {.Kind = Ball ? PhysicsShapeKind::Ball : PhysicsShapeKind::Box, .Size = Size},
				.Anchored = Fixed, .MovingBodyCCD = Bullet});
			Require(Id.IsValid(), "referenced body admission");
			Require(Solver.GetBodyPosition(Id) == Point, "body position rounded at creation");
			return Id;
		}

		D Read(PhysicsBodyId Body) const { return Solver.GetBodyPosition(Body).value(); }

		PhysicsStepResult Advance() {
			auto Step = World.Step({});
			Require(!Step.EventsTruncated && !Step.ConstraintEventsTruncated && Step.BrokenConstraints.empty(),
				"step truncated or unexpectedly broke a joint");
			return Step;
		}
	};

	void AdmissionAndMotion(WorldOrigin Origin) {
		Fixture F;
		const D Local(63.875123, 1.125, -63.875), Start = Origin.Position() + Local;
		const auto Body = F.Add(Start);
		auto Description = F.World.GetBodyState(Body)->Description;
		Require(!F.World.UpdateBody(Body, Description).Succeeded() &&
			!F.World.ApplyImpulseAtPosition(Body, V(1, 0, 0), V(Start)).Succeeded(),
			"accepted a projected update for a referenced body");
		Description.Transform.Position = V(Local);
		Description.Friction = .41f;
		Description.SleepEnabled = false;
		Require(!F.Solver.UpdateBodyIn(Body, Origin, Local + D(.25), Description).Succeeded() &&
			!F.Solver.CreateBodyIn(Origin, D(2049, 0, 0), Description).IsValid() &&
			!F.Solver.CreateBodyIn({16777217, 0, 0}, Local, Description).IsValid() &&
			!F.Solver.CreateBodyIn(Origin, D(std::numeric_limits<double>::quiet_NaN()), Description).IsValid() &&
			F.Read(Body) == Start, "invalid coordinate mutated solver");
		Require(F.Solver.UpdateBodyIn(Body, Origin, Local, Description).Succeeded() && F.Read(Body) == Start,
			"referenced property update rounded position");
		Require(!F.Solver.ApplyImpulseIn(Body, V(.1f, 0, 0), {9000, -3000, 0}, {}).Succeeded() &&
			F.Solver.ApplyImpulseIn(Body, V(.1f, 0, 0), Origin, Local).Succeeded() &&
			glm::length(F.World.GetBodyState(Body)->AngularVelocity) < 1e-5f, "wrong point impulse");

		Require(F.World.SetLinearVelocity(Body, {.06f, 0, 0}).Succeeded(), "set velocity");
		D Previous = Start;
		for (int I = 1; I <= 1000; ++I) {
			F.Advance();
			const D Now = F.Read(Body);
			Require(Now.x > Previous.x && glm::length(Now - Start - D(I * .001, 0, 0)) < .00001,
				"lost single millimetre or accumulated drift");
			if (I % 100 == 0) {
				const auto Near = WorldOrigin::Near(Now).value();
				auto Next = F.World.GetBodyState(Body)->Description;
				const D Projected = *Near.ToLocal(Now);
				Next.Transform.Position = V(Projected);
				Next.Friction = .5f + .01f * (I / 100);
				Require(F.Solver.UpdateBodyIn(Body, Near, Projected, Next).Succeeded() && F.Read(Body) == Now,
					"material edit altered position");
			}
			Previous = Now;
		}
		Require(F.World.DestroyBody(Body).Succeeded(), "retire body");
		const auto Replacement = F.Add(Start);
		Require(!F.Solver.GetBodyPosition(Body) && !F.Solver.UpdateBodyIn(Body, Origin, Local, Description).Succeeded() &&
			F.Read(Replacement) == Start, "stale body affected replacement");
	}

	void Queries(WorldOrigin Origin) {
		Fixture F;
		const D Base = Origin.Position();
		const auto Wall = F.Add(Base + D(64.5, 0, 0), {1, 8, 4}, true);
		for (int Sign : {-1, 1}) {
			for (double Edge : {.0001, .001, .01}) {
				for (int Offset : {-128, 0, 128}) {
					const WorldOrigin View{Origin.X + Offset, Origin.Y, Origin.Z};
					const D Local(63.875 - Offset, .125, 2. + Sign * Edge);
					const auto Ray = F.Solver.RaycastIn(View, Local, {.Origin = V(Local), .Direction = {3, 0, 0}});
					Require(Ray.Succeeded() && Ray.Candidates.size() == std::size_t(Sign < 0), "wrong ray owner");
					if (Sign < 0) {
						const auto &Hit = Ray.Candidates.front();
						Require(Hit.Body == Wall && std::abs(Hit.Distance - .125f) < .0001f &&
							glm::length(D(Hit.Position) + View.Position() - (Base + D(64, .125, Local.z))) < .0001,
							"hit projected before subtraction");
					}
				}
			}
		}
		const D Local(63.000111, 0, 0);
		int Covered = 0;
		PhysicsKinematicMotionRequest Request{
			.Position = V(Local), .Radius = .25f, .Height = 1.25f, .Translation = {2, 0, 0},
			.IsCenterCovered = [&](V P) { ++Covered; return P.x >= 63 && P.x < 66; }, .PrecisePosition = Local};
		const auto Stop = F.Solver.MoveKinematicCapsuleIn(Origin, Request);
		Require(Stop.Succeeded() && Stop.Collided && Covered >= 2 && Stop.PrecisePosition &&
			std::abs(Stop.PrecisePosition->x - 63.75) < .007, "wall sweep missed or invalid local coverage");
		Request.IsCenterCovered = [](V P) { return P.x < 64.f; };
		Require(!F.Solver.MoveKinematicCapsuleIn(Origin, Request).Succeeded(), "coverage denial ignored");
		Request.PrecisePosition.reset();
		Require(!F.Solver.MoveKinematicCapsuleIn(Origin, Request).Succeeded() &&
			!F.Solver.RaycastIn(Origin, Local, {.Direction = {1, 0, 0}}).Succeeded(), "missing or inconsistent source");
	}

	void ContactAndSleep(WorldOrigin Origin) {
		Fixture F({0, -9.8125f, 0});
		const D Base = Origin.Position();
		const auto Ground = F.Add(Base + D(0, -.5625, 0), {12, 1, 12}, true);
		const auto A = F.Add(Base + D(0, 4, 0)), B = F.Add(Base + D(0, 5.125, 0));
		int Contacts = 0;
		for (int Tick = 0; Tick < 720; ++Tick) {
			const auto Result = F.Advance();
			for (const auto &Event : Result.Contacts)
				Contacts += Event.Phase == PhysicsContactPhase::Began ? 1 : -1;
			if (Tick < 420) continue;
			const auto P = F.Read(A), Q = F.Read(B);
			const int Offset = Tick % 2 ? 128 : -128;
			const WorldOrigin View{Origin.X + Offset, Origin.Y, Origin.Z};
			const D Ray(-Offset, 5, 0);
			const auto Hit = F.Solver.RaycastIn(View, Ray, {.Origin = V(Ray), .Direction = {0, -7, 0}});
			Require(Hit.Succeeded() && !Hit.Candidates.empty() && Hit.Candidates.front().Body == B &&
				Contacts >= 2 && F.World.IsBodyValid(Ground), "lost contact or wrong sleeping-stack owner");
			Require(!F.World.GetBodyState(A)->Awake && !F.World.GetBodyState(B)->Awake &&
				std::abs(P.y - Base.y - .4375) < .002 && std::abs(Q.y - P.y - 1.) < .002,
				"view changed sleep or contact separation");
		}
	}

	void MovingChains() {
		Fixture F;
		constexpr int Length = 65;
		std::array<std::array<PhysicsBodyId, Length>, 2> Chains{};
		auto Start = [](int Side, int I) {
			const double Base = Side == 0 ? 10000000. : -10000000.;
			return D(Base, -Base, Base + 2. * I);
		};
		for (int Side : {0, 1}) {
			auto &Chain = Chains[Side];
			for (int I = 0; I < Length; ++I) {
				Chain[I] = F.Add(Start(Side, I), V(.5f));
				if (I > 0) {
					const auto Joint = F.World.CreateConstraint({.Kind = PhysicsConstraintKind::Distance,
						.BodyA = Chain[I - 1], .BodyB = Chain[I], .RestLength = 2.f});
					Require(Joint.IsValid(), "distant link refused");
				}
				Require(F.World.SetLinearVelocity(Chain[I], {Side ? 12.f : -12.f, 0, 0}).Succeeded(), "chain velocity");
			}
		}
		for (int Tick = 1; Tick <= 1280; ++Tick) {
			F.Advance();
			for (int Side : {0, 1}) {
				const auto &Chain = Chains[Side];
				const auto Center = F.Read(Chain[32]);
				const auto View = WorldOrigin::Near(Center).value();
				for (int I = 0; I < Length; ++I) {
					const auto Point = F.Read(Chain[I]);
					const auto Relative = View.ToLocal(Point);
					const auto Expected = Start(Side, I) + D((Side ? .2 : -.2) * Tick, 0, 0);
					Require(Relative && glm::length(Point - Expected) < .0005 &&
						glm::length(View.Position() + D(V(*Relative)) - Expected) < .0005, "rolling chain drift");
					if (I) Require(std::abs(glm::length(Point - F.Read(Chain[I - 1])) - 2.) < .001, "chain stretched");
				}
			}
		}
	}

	void Traverse() {
		// Follow one capsule across 156,250 reference boundaries and back. No
		// solver bodies, joints or observers are rewritten to change the view.
		Fixture F;
		D Point(-10000000., .1234567, -.31234);
		for (int Sign : {1, -1}) {
			int Changed = 0;
			const auto Initial = Point;
			auto Prior = WorldOrigin::Near(Point).value();
			const V Delta(16.f * Sign, 0, 0);
			for (int I = 1; I <= 1250000; ++I) {
				const auto Reference = WorldOrigin::Near(Point).value();
				const D Local = Reference.ToLocal(Point).value();
				if (Reference != Prior) ++Changed;
				Prior = Reference;
				const auto Motion = F.Solver.MoveKinematicCapsuleIn(Reference,
					{.Position = V(Local), .Translation = Delta, .PrecisePosition = Local});
				Require(Motion.Succeeded() && Motion.PrecisePosition && !Motion.Collided, "unobstructed sweep failed");
				Point = Reference.ToWorld(*Motion.PrecisePosition).value();
				Require(Point == Initial + D(Delta) * double(I), "motion discontinuity at frame boundary");
			}
			Require(Changed == 156250, "missed reference transition");
		}
	}

	struct Impact {
		double Travel{}, Gap{};
		std::size_t Events{};
		int Begins{};
	};

	std::array<Impact, 12> Fire(WorldOrigin Origin, bool Moving, bool Ball, float Speed) {
		Fixture F;
		const D Point = Origin.Position() + D(63.125, .1875, 0);
		const auto Wall = F.Add(Point + D(1.5, 0, 0), {.125f, 4, 4}, !Moving);
		if (Moving) Require(F.World.SetLinearVelocity(Wall, {-2, 0, 0}).Succeeded(), "target velocity");
		const auto Bullet = F.Add(Point, V(.25f), false, true, Ball);
		Require(F.World.SetLinearVelocity(Bullet, {Speed, 0, 0}).Succeeded(), "projectile velocity");
		std::array<Impact, 12> Trace{};
		int Began = 0;
		for (auto &Frame : Trace) {
			const auto Step = F.Advance();
			const auto Position = F.Read(Bullet).x;
			const auto Target = F.Read(Wall).x;
			Require(Position < Target, "projectile crossed the target");
			Frame = {Position - Point.x, Target - Position - .1875, Step.Contacts.size()};
			for (const auto &Event : Step.Contacts) {
				Require((Event.BodyA == Bullet && Event.BodyB == Wall) ||
					(Event.BodyB == Bullet && Event.BodyA == Wall), "wrong impact owner");
				if (Event.Phase == PhysicsContactPhase::Began) ++Frame.Begins;
			}
			Began += Frame.Begins;
		}
		// CCD stops the first sweep at the surface. Subsequent ticks can
		// rebound or settle under the normal contact solver. Check them
		// against the near control, without imposing a stationary projectile.
		Require(Trace.front().Travel > 1.25 && std::abs(Trace.front().Gap) < .007 && Began == 1,
			"missed or premature CCD impact");
		return Trace;
	}

	void Projectiles(WorldOrigin Origin) {
		for (bool Moving : {false, true}) for (bool Ball : {false, true}) for (float Speed : {95.f, 114.f, 180.f, 360.f}) {
			const auto Near = Fire({}, Moving, Ball, Speed);
			const auto Far = Fire(Origin, Moving, Ball, Speed);
			for (std::size_t I = 0; I < Near.size(); ++I)
				Require(std::abs(Near[I].Gap - Far[I].Gap) <= .002 &&
					std::abs(Near[I].Travel - Far[I].Travel) <= .002 && Near[I].Events == Far[I].Events &&
					Near[I].Begins == Far[I].Begins, "distance changed impact or contact sequence");
		}
	}

	void WorldReadback(WorldOrigin Origin, bool Expected) {
		auto Game = std::make_shared<DataModel>();
		Game->InitializeWorldOrigin(Origin);
		auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		Space->SetGravity(0);
		const auto Frame = *Space->GetWorldFrame();
		auto Member = std::make_shared<Part>();
		Member->SetSize({1, 1, 1});
		Member->SetCFrame(CFrame(1024, 2, 0));
		Member->SetParent(Space);
		Member->SetLinearVelocity({.06f, 0, 0});
		const auto Id = Member->GetObjectId();
		const auto Read = [&] { return Space->ReadPhysicsWorldPosition(Frame, Id); };
		for (int Tick = 1; Tick <= 25; ++Tick) {
			Space->StepPhysics(1. / 60., std::nullopt);
			const auto Point = Read();
			Require(Point.has_value() == Expected, "missing or simulated mixed solver support");
			if (Expected) {
				const auto Reference = Origin.Position() + D(1024. + .001 * Tick, 2., 0);
				Require(glm::length(*Point - Reference) < .000003, "physics projection fed back into authority");
				// Write just a material, using the graph's current projected CFrame.
				Member->SetFriction(.25f + Tick * .01f);
				Require(!Read(), "unsynchronized read returned stale position");
			}
		}
		Space->StepPhysics(1. / 60., std::nullopt);
		auto Other = Frame;
		++Other.Activation;
		Require(!Space->ReadPhysicsWorldPosition(Other, Id), "stale activation read a position");
		Member->Destroy();
		Require(!Read(), "removed member supplied a position");
		Game->Destroy();
	}
}

int main() try {
	BootstrapNativeRuntimeSchema();
	PhysicsWorld World(PhysicsWorldConfig{});
#ifdef GARGANTUAN_EXPECT_WORLD_TRANSLATION
	constexpr bool Mixed = true;
#else
	constexpr bool Mixed = false;
#endif
	Require((World.GetWorldTranslation() != nullptr) == Mixed, "unexpected solver ABI");
	for (int X : {0, 10000, -10000, 100000, -100000, 1000000, -1000000, 10000000, -10000000}) {
		const WorldOrigin Origin{X, -X, X};
		WorldReadback(Origin, Mixed);
		if (!Mixed) continue;
		AdmissionAndMotion(Origin);
		Queries(Origin);
		ContactAndSleep(Origin);
		Projectiles(Origin);
	}
	if (Mixed) {
		MovingChains();
		Traverse();
		std::cout << "[Physics:Coordinates] 9 placements, contacts, queries, CCD, constraints and 312500 view changes passed\n";
	} else std::cout << "[Physics:Coordinates] Compact solver refused unsupported translation at all 9 placements\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Physics:Coordinates] " << Error.what() << '\n';
	return 1;
}
