#pragma once

#include "gargantuan/classes/GuiInputEvent.hpp"
#include "gargantuan/classes/generated/GuiBase2d.hpp"

namespace gargantuan {
	G_ENUM(AccessibilityRole, Automatic, None, Group, Text, Image, Button, TextBox, ScrollView);

	class GuiRuntime;
	class GuiBase2d : public GuiBase {
		I_GuiBase2d;

		friend class GuiRuntime;

	  public:
		void CommitRuntimeGeometry(Vector2 PositionValue, Vector2 SizeValue, float RotationValue) {
			const bool PositionChanged = AbsolutePosition != PositionValue;
			const bool SizeChanged = AbsoluteSize != SizeValue;
			const bool RotationChanged = AbsoluteRotation != RotationValue;
			AbsolutePosition = PositionValue;
			AbsoluteSize = SizeValue;
			AbsoluteRotation = RotationValue;
			if (PositionChanged) NotifyNativePropertyCommitted("AbsolutePosition");
			if (SizeChanged) NotifyNativePropertyCommitted("AbsoluteSize");
			if (RotationChanged) NotifyNativePropertyCommitted("AbsoluteRotation");
		}
	};
}
