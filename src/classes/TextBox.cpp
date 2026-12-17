#include "gargantuan/classes/TextBox.hpp"

namespace gargantuan {
	void TextBox::CommitRuntimeEditing(int Caret, int Selection, int Length, std::string Composition) {
		const bool CaretChanged = CaretPosition != Caret, StartChanged = SelectionStart != Selection;
		const bool LengthChanged = SelectionLength != Length, CompositionChanged = CompositionText != Composition;
		CaretPosition = Caret; SelectionStart = Selection; SelectionLength = Length; CompositionText = std::move(Composition);
		if (CaretChanged) NotifyNativePropertyCommitted("CaretPosition");
		if (StartChanged) NotifyNativePropertyCommitted("SelectionStart");
		if (LengthChanged) NotifyNativePropertyCommitted("SelectionLength");
		if (CompositionChanged) NotifyNativePropertyCommitted("CompositionText");
	}
	TextBox::TextBox() {
		GuiState = Enums::GuiState::Idle;
	}
}
