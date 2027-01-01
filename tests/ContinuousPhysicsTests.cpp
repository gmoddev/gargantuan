// Copyright (c) 2027 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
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

	void Traverse(bool WithGates) {
		// Follow one capsule across 156,250 reference boundaries and back. No
		// solver bodies, joints or observers are rewritten to change the view.
		Fixture F;
		D Point(-10000000., .1234567, -.31234);
		// The same world remains live on the return trip. Install thin gates
		// on both sides of the power-of-two seams and at each test magnitude.
		// Aim at each gate from the approaching direction, verify the owner
		// with the same reference, and retire it only after a confirmed stop.
		constexpr std::array<double, 17> Gates{
			-9999936., -8388608., -1000000., -100000., -65536., -10000., -128., -64., 0.,
			64., 128., 10000., 65536., 100000., 1000000., 8388608., 9999936.};
		for (int Sign : {1, -1}) {
			int Changed = 0;
			const D Initial(Sign * -10000000., .1234567, -.31234);
			const auto Count = WithGates ? Gates.size() : 0;
			auto Prior = WorldOrigin::Near(Point).value();
			const V Delta(16.f * Sign, 0, 0);
			std::array<PhysicsBodyId, Gates.size()> Barriers{};
			for (std::size_t I = 0; I < Count; ++I) {
				const auto X = Gates[Sign > 0 ? I : Gates.size() - 1 - I];
				Barriers[I] = F.Add(D(X, 0, 0), {.125f, 6, 6}, true);
			}
			std::size_t Next = 0;
			for (int I = 1; I <= 1250000; ++I) {
				const auto Reference = WorldOrigin::Near(Point).value();
				const D Local = Reference.ToLocal(Point).value();
				if (Reference != Prior) ++Changed;
				Prior = Reference;
				auto Move = [&](D From, V Command) {
					auto M = F.Solver.MoveKinematicCapsuleIn(Reference,
						{.Position = V(From), .Translation = Command, .PrecisePosition = From});
					Require(M.Succeeded() && M.PrecisePosition && !M.PlanesTruncated, "incomplete crossing sweep");
					if (!M.Collided)
						Require(*M.PrecisePosition == From + D(Command), "unobstructed sweep changed displacement");
					return M;
				};
				auto Motion = Move(Local, Delta);
				const D Expected = Initial + D(Delta) * double(I);
				const bool Gate = Next < Count && Expected.x == Gates[Sign > 0 ? Next : Gates.size() - 1 - Next];
				Require(Motion.Collided == Gate, "tunnelled or collided with an absent gate");
				if (Gate) {
					const auto Hit = F.Solver.RaycastIn(Reference, Local, {.Origin = V(Local), .Direction = Delta});
					Require(Hit.Succeeded() && Hit.Candidates.size() == 1 &&
						Hit.Candidates.front().Body == Barriers[Next], "ray and sweep owner disagreed");
					const auto Stop = Reference.ToWorld(*Motion.PrecisePosition).value();
					Require(std::abs((Expected.x - Stop.x) * Sign - 1.0625) < .007, "gate stop drift");
					Require(F.World.DestroyBody(Barriers[Next++]).Succeeded(), "gate removal");
					Motion = Move(*Motion.PrecisePosition, V(Expected - Stop));
					Require(!Motion.Collided, "retired gate still blocks crossing");
				}
				Point = Reference.ToWorld(*Motion.PrecisePosition).value();
				// The remaining distance past a stop is sent as binary32.
				// At 1.0575 m this can round by 2^-24 m. Allow two binary64
				// units at 10,000 km for global conversions. The ungated
				// control and each free local displacement remain exact.
				constexpr double Limit = 0x1p-24 + 2 * 0x1p-29;
				Require(WithGates ? glm::length(Point - Expected) <= Limit : Point == Expected,
					"motion discontinuity at frame boundary");
			}
			Require(Next == Count && Changed == 156250, "missed gate or reference transition");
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

	void MovingView(int X) {
		auto Game = std::make_shared<DataModel>();
		const WorldOrigin Origin{X, -X, X};
		Game->InitializeWorldOrigin(Origin);
		auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Other = std::make_shared<SpatialRegion>();
		Other->SetParent(Space);
		Space->SetGravity(0);
		const auto Frame = Space->GetWorldFrame().value();
		const auto Body = std::make_shared<Part>();
		const D Start(0, 2.125, -.25);
		Body->SetCFrame(CFrame(V(Start)));
		Body->SetParent(Space);
		const auto Key = Body->GetObjectId();
		const double Sign = X > 0 ? -1. : 1.;
		D Target = Start;
		auto Last = Origin;
		int Changes = 0;
		int Withheld = 0;
		constexpr int CruiseSteps = 50000;
		PhysicsBodyId Owner;
		const auto Advance = [&](double Distance, int Count) {
			const V Velocity(float(Distance * 60.), 0, 0);
			Body->SetLinearVelocity(Velocity);
			for (int I = 0; I < Count; ++I) {
				const bool FineStep = std::abs(Distance) < .01;
				const auto Previous = Body->GetCFrame().Position.x;
				if (FineStep) Body->SetFriction(I % 2 ? .25f : .2f);
				Space->StepPhysics(1. / 60., {});
				if (FineStep && Body->GetCFrame().Position.x == Previous) ++Withheld;
				Target.x += Distance;
				const D Expected = Origin.Position() + Target;
				const auto View = WorldOrigin::Near(Expected).value();
				Changes += Last != View;
				Last = View;
				const auto Revision = Game->GetAuthoritativeRevision();
				const auto Cursor = ChangeJournal::Get().CreateCursor(Frame.Scope);
				const auto Pose = Body->GetCFrame();
				const auto Sample = Space->CapturePhysicsBody(Frame, Key);
				Require(Sample.has_value(), "missing pose sample");
				const auto A = Sample->Project(View);
				const WorldOrigin Second{View.X + 128, View.Y, View.Z};
				const auto B = Sample->Project(Second);
				const auto Independent = Space->ProjectPhysicsBody(Frame, Key, Second);
				Require(B && Independent && B->AbsolutePosition == Independent->AbsolutePosition &&
					B->Transform.Position == Independent->Transform.Position && B->View == Independent->View,
					"shared pose disagrees with current view");
				Require(A && B && A->Part == Key && A->View == View && A->Frame == Frame &&
					B->Part == Key && B->View == Second && B->Frame == Frame && A->Awake && B->Awake &&
					A->LinearVelocity == Velocity && B->LinearVelocity == Velocity &&
					A->AbsolutePosition == B->AbsolutePosition && A->Transform.Rotation == B->Transform.Rotation,
					"views observed different rigid bodies");
				Require(glm::length(A->AbsolutePosition - Expected) < .0005 &&
					glm::length(*View.ToWorld(D(A->Transform.Position)) - Expected) < .0005 &&
					glm::length(*Second.ToWorld(D(B->Transform.Position)) - Expected) < .0005,
					"moving view lost translation");
				if (std::abs(Target.x) > 2049.)
					Require(!Space->ReadPhysicsWorldPosition(Frame, Key), "fixed local window silently expanded");
				if (!Owner.IsValid()) Owner = Space->PartBodies.at(Key);
				Require(Space->PartBodies.at(Key) == Owner && Space->GetWorldFrame() == Frame &&
					Body->GetCFrame().Position == Pose.Position && Revision == Game->GetAuthoritativeRevision() &&
					Cursor.NextSequence == ChangeJournal::Get().CreateCursor(Frame.Scope).NextSequence,
					"view switch moved or replaced a body");
			}
		};
		// Reach a displacement where one ordinary float step exceeds
		// seven millimetres, without replacing the body or its solver.
		Advance(Sign * 2., CruiseSteps);
		Advance(Sign * .001, 1000);
		const auto Receipt = Space->CapturePhysicsBody(Frame, Key).value();
		const auto Held = Receipt.Project(Last);
		Require(!Receipt.Project({16777217, 0, 0}) && !Receipt.Project(Origin), "sample escaped local bounds");
		Require(Held && !Space->ProjectPhysicsBody(Frame, Key, {16777217, 0, 0}) &&
			!Space->ProjectPhysicsBody(*Other->GetWorldFrame(), Key, Last) &&
			!Other->ProjectPhysicsBody(Frame, Key, Last), "unscoped view admitted");
		Advance(Sign * -.001, 1000);
		Advance(Sign * -2., CruiseSteps);
		const auto Final = Space->ReadPhysicsWorldPosition(Frame, Key);
		Require(Withheld > 1500, "route did not exercise sub-ULP steps");
		Require(Changes >= 1500 && Final && glm::length(*Final - Origin.Position() - Start) < .0005 &&
			std::abs(Held->AbsolutePosition.x - X - Sign * (2. * CruiseSteps + 1.)) < .0005,
			"round trip or retained view changed");
		Body->Destroy();
		Require(!Space->CapturePhysicsBody(Frame, Key) && !Space->ProjectPhysicsBody(Frame, Key, Origin),
			"retired part projected");
		Game->Destroy();
		// Last now follows the returned body. The outward observation is
		// outside that window but must still project in its original view.
		Require(!Receipt.Project(Last), "retained sample followed the live body home");
		const auto Again = Receipt.Project(Held->View);
		Require(Again && Again->AbsolutePosition == Held->AbsolutePosition &&
			Again->Transform.Position == Held->Transform.Position && Again->Frame == Frame &&
			Again->Part == Key && Again->View == Held->View && Again->Awake == Held->Awake &&
			Again->Transform.Rotation == Held->Transform.Rotation &&
			Again->LinearVelocity == Held->LinearVelocity && Again->AngularVelocity == Held->AngularVelocity,
			"retained observation depended on a live owner");
	}

	void SubstepEdits(WorldOrigin Origin) {
		// Below CFrame::FuzzyEq, 180 steps of 6 micrometres still add up
		// to over 1 mm. A friction edit cannot own a new translation.
		for (float X : {0.f, -32.f, 64.f, 128.f, 1024.f}) {
			auto Game = std::make_shared<DataModel>();
			Game->InitializeWorldOrigin(Origin);
			auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
			Space->SetGravity(0);
			const auto Frame = Space->GetWorldFrame().value();
			const auto Body = std::make_shared<Part>();
			Body->SetCFrame(CFrame(X, 2, 0));
			Body->SetSleepEnabled(false);
			Body->SetLinearDamping(0);
			Body->SetParent(Space);
			const auto Id = Body->GetObjectId();
			Body->SetLinearVelocity({.00036f, 0, 0});
			int Signals = 0;
			auto Subscription = Body->GetPropertyChangedSignal("CFrame")->Connect(
				[&](std::monostate) { ++Signals; });
			double Prior = X;
			for (int Tick = 1; Tick <= 180; ++Tick) {
				const auto Previous = Body->GetCFrame();
				const auto Before = Signals;
				Body->SetFriction(Tick % 2 ? .2f : .25f);
				Space->StepPhysics(1. / 60., {});
				const auto View = Space->ProjectPhysicsBody(Frame, Id, Origin);
				Require(View && View->Awake, "unavailable body after friction update");
				const auto Local = View->AbsolutePosition.x - double(Origin.X);
				Require(Local > Prior && std::abs(Local - X - .000006 * Tick) < .00000001,
					"friction rewound slow rigid motion");
				Require(Body->GetCFrame().FuzzyEq(View->Transform) &&
					Signals == Before + !Previous.FuzzyEq(View->Transform),
					"missing or synthetic projected pose event");
				Prior = Local;
			}
			if (X == 0) {
				// Force one more withheld pose. Even an explicit authoring
				// edit smaller than the signal threshold must take effect.
				Space->StepPhysics(1. / 60., {});
				const auto Desired = Body->GetCFrame().Position.x - .000003f;
				Body->SetCFrame(CFrame(Desired, 2, 0));
				Body->SetFriction(.35f);
				Space->StepPhysics(0., {});
				const auto Applied = Space->ReadPhysicsWorldPosition(Frame, Id);
				Require(Applied && Applied->x == Origin.X + double(Desired), "small explicit placement ignored");
			}
			Body->SetCFrame(CFrame(X + .25f, 2, 0));
			Body->SetLinearVelocity({0, 0, 0});
			Body->SetFriction(.55f);
			Space->StepPhysics(1. / 60., {});
			const auto Changed = Space->ReadPhysicsWorldPosition(Frame, Id);
			Require(Changed && *Changed == Origin.Position() + D(X + .25, 2, 0),
				"explicit translation lost behind material update");
			Subscription->Disconnect();
			Game->Destroy();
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
		SubstepEdits(Origin);
		AdmissionAndMotion(Origin);
		Queries(Origin);
		ContactAndSleep(Origin);
		Projectiles(Origin);
	}
	if (Mixed) {
		for (int X : {0, 10000000, -10000000}) MovingView(X);
		MovingChains();
		Traverse(false);
		Traverse(true);
		std::cout << "[Physics:Coordinates] 9 placements, contacts, queries, CCD, constraints and 312500 view changes per traversal passed\n";
	} else std::cout << "[Physics:Coordinates] Compact solver refused unsupported translation at all 9 placements\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Physics:Coordinates] " << Error.what() << '\n';
	return 1;
}
