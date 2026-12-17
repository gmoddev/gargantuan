#include "gargantuan/classes/ScrollingFrame.hpp"

namespace gargantuan {
	void ScrollingFrame::CommitRuntimeContentExtent(Vector2 Value) {
		if (ContentExtent == Value) return;
		ContentExtent = Value; NotifyNativePropertyCommitted("ContentExtent");
	}
	ScrollingFrame::ScrollingFrame() {
		ClipsDescendants = true;
		GuiState = Enums::GuiState::Idle;
	}
}
