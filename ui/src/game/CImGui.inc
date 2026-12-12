// Written by ui/tools/generate_cimgui.py.
API(ImGuiContext*) igGetCurrentContext() { return ImGui::GetCurrentContext(); }
API(ImDrawData*) igGetDrawData() { return ImGui::GetDrawData(); }
API(bool) igBegin(const char* name, bool* p_open, int flags) { return ImGui::Begin(name, p_open, OldWindowFlags(flags)); }
API(void) igEnd() { return ImGui::End(); }
API(bool) igBeginChild_Str(const char* str_id, ImVec2 size, ImGuiChildFlags child_flags, int window_flags) { return ImGui::BeginChild(str_id, size, child_flags, OldWindowFlags(window_flags)); }
API(bool) igBeginChild_ID(ImGuiID id, ImVec2 size, ImGuiChildFlags child_flags, int window_flags) { return ImGui::BeginChild(id, size, child_flags, OldWindowFlags(window_flags)); }
API(void) igEndChild() { return ImGui::EndChild(); }
API(bool) igIsWindowAppearing() { return ImGui::IsWindowAppearing(); }
API(bool) igIsWindowCollapsed() { return ImGui::IsWindowCollapsed(); }
API(bool) igIsWindowFocused(ImGuiFocusedFlags flags) { return ImGui::IsWindowFocused(flags); }
API(bool) igIsWindowHovered(ImGuiHoveredFlags flags) { return ImGui::IsWindowHovered(flags); }
API(ImDrawList*) igGetWindowDrawList() { return ImGui::GetWindowDrawList(); }
API(void) igGetWindowPos(ImVec2* out) { *out = ImGui::GetWindowPos(); }
API(void) igGetWindowSize(ImVec2* out) { *out = ImGui::GetWindowSize(); }
API(float) igGetWindowWidth() { return ImGui::GetWindowWidth(); }
API(float) igGetWindowHeight() { return ImGui::GetWindowHeight(); }
API(void) igSetNextWindowPos(ImVec2 pos, ImGuiCond cond, ImVec2 pivot) { return ImGui::SetNextWindowPos(pos, cond, pivot); }
API(void) igSetNextWindowSize(ImVec2 size, ImGuiCond cond) { return ImGui::SetNextWindowSize(size, cond); }
API(void) igSetNextWindowSizeConstraints(ImVec2 size_min, ImVec2 size_max, ImGuiSizeCallback custom_callback, void* custom_callback_data) { return ImGui::SetNextWindowSizeConstraints(size_min, size_max, custom_callback, custom_callback_data); }
API(void) igSetNextWindowContentSize(ImVec2 size) { return ImGui::SetNextWindowContentSize(size); }
API(void) igSetNextWindowCollapsed(bool collapsed, ImGuiCond cond) { return ImGui::SetNextWindowCollapsed(collapsed, cond); }
API(void) igSetNextWindowFocus() { return ImGui::SetNextWindowFocus(); }
API(void) igSetNextWindowScroll(ImVec2 scroll) { return ImGui::SetNextWindowScroll(scroll); }
API(void) igSetNextWindowBgAlpha(float alpha) { return ImGui::SetNextWindowBgAlpha(alpha); }
API(void) igSetWindowPos_Vec2(ImVec2 pos, ImGuiCond cond) { return ImGui::SetWindowPos(pos, cond); }
API(void) igSetWindowSize_Vec2(ImVec2 size, ImGuiCond cond) { return ImGui::SetWindowSize(size, cond); }
API(void) igSetWindowCollapsed_Bool(bool collapsed, ImGuiCond cond) { return ImGui::SetWindowCollapsed(collapsed, cond); }
API(void) igSetWindowFocus_Nil() { return ImGui::SetWindowFocus(); }
API(void) igSetWindowPos_Str(const char* name, ImVec2 pos, ImGuiCond cond) { return ImGui::SetWindowPos(name, pos, cond); }
API(void) igSetWindowSize_Str(const char* name, ImVec2 size, ImGuiCond cond) { return ImGui::SetWindowSize(name, size, cond); }
API(void) igSetWindowCollapsed_Str(const char* name, bool collapsed, ImGuiCond cond) { return ImGui::SetWindowCollapsed(name, collapsed, cond); }
API(void) igSetWindowFocus_Str(const char* name) { return ImGui::SetWindowFocus(name); }
API(float) igGetScrollX() { return ImGui::GetScrollX(); }
API(float) igGetScrollY() { return ImGui::GetScrollY(); }
API(void) igSetScrollX_Float(float scroll_x) { return ImGui::SetScrollX(scroll_x); }
API(void) igSetScrollY_Float(float scroll_y) { return ImGui::SetScrollY(scroll_y); }
API(float) igGetScrollMaxX() { return ImGui::GetScrollMaxX(); }
API(float) igGetScrollMaxY() { return ImGui::GetScrollMaxY(); }
API(void) igSetScrollHereX(float center_x_ratio) { return ImGui::SetScrollHereX(center_x_ratio); }
API(void) igSetScrollHereY(float center_y_ratio) { return ImGui::SetScrollHereY(center_y_ratio); }
API(void) igSetScrollFromPosX_Float(float local_x, float center_x_ratio) { return ImGui::SetScrollFromPosX(local_x, center_x_ratio); }
API(void) igSetScrollFromPosY_Float(float local_y, float center_y_ratio) { return ImGui::SetScrollFromPosY(local_y, center_y_ratio); }
API(void) igPopFont() { return ImGui::PopFont(); }
API(ImFont*) igGetFont() { return ImGui::GetFont(); }
API(float) igGetFontSize() { return ImGui::GetFontSize(); }
API(void) igPushStyleColor_U32(int idx, ImU32 col) { return ImGui::PushStyleColor(OldCol(idx), col); }
API(void) igPushStyleColor_Vec4(int idx, ImVec4 col) { return ImGui::PushStyleColor(OldCol(idx), col); }
API(void) igPopStyleColor(int count) { return ImGui::PopStyleColor(count); }
API(void) igPushStyleVar_Float(int idx, float val) { return ImGui::PushStyleVar(OldStyleVar(idx), val); }
API(void) igPushStyleVar_Vec2(int idx, ImVec2 val) { return ImGui::PushStyleVar(OldStyleVar(idx), val); }
API(void) igPopStyleVar(int count) { return ImGui::PopStyleVar(count); }
API(void) igPopItemFlag() { return ImGui::PopItemFlag(); }
API(void) igPushItemWidth(float item_width) { return ImGui::PushItemWidth(item_width); }
API(void) igPopItemWidth() { return ImGui::PopItemWidth(); }
API(void) igSetNextItemWidth(float item_width) { return ImGui::SetNextItemWidth(item_width); }
API(float) igCalcItemWidth() { return ImGui::CalcItemWidth(); }
API(void) igPushTextWrapPos(float wrap_local_pos_x) { return ImGui::PushTextWrapPos(wrap_local_pos_x); }
API(void) igPopTextWrapPos() { return ImGui::PopTextWrapPos(); }
API(void) igGetFontTexUvWhitePixel(ImVec2* out) { *out = ImGui::GetFontTexUvWhitePixel(); }
API(ImU32) igGetColorU32_Col(int idx, float alpha_mul) { return ImGui::GetColorU32(OldCol(idx), alpha_mul); }
API(ImU32) igGetColorU32_Vec4(ImVec4 col) { return ImGui::GetColorU32(col); }
API(ImU32) igGetColorU32_U32(ImU32 col, float alpha_mul) { return ImGui::GetColorU32(col, alpha_mul); }
API(const ImVec4*) igGetStyleColorVec4(int idx) { return &ImGui::GetStyleColorVec4(OldCol(idx)); }
API(void) igGetCursorScreenPos(ImVec2* out) { *out = ImGui::GetCursorScreenPos(); }
API(void) igSetCursorScreenPos(ImVec2 pos) { return ImGui::SetCursorScreenPos(pos); }
API(void) igGetContentRegionAvail(ImVec2* out) { *out = ImGui::GetContentRegionAvail(); }
API(void) igGetCursorPos(ImVec2* out) { *out = ImGui::GetCursorPos(); }
API(float) igGetCursorPosX() { return ImGui::GetCursorPosX(); }
API(float) igGetCursorPosY() { return ImGui::GetCursorPosY(); }
API(void) igSetCursorPos(ImVec2 local_pos) { return ImGui::SetCursorPos(local_pos); }
API(void) igSetCursorPosX(float local_x) { return ImGui::SetCursorPosX(local_x); }
API(void) igSetCursorPosY(float local_y) { return ImGui::SetCursorPosY(local_y); }
API(void) igGetCursorStartPos(ImVec2* out) { *out = ImGui::GetCursorStartPos(); }
API(void) igSeparator() { return ImGui::Separator(); }
API(void) igSameLine(float offset_from_start_x, float spacing) { return ImGui::SameLine(offset_from_start_x, spacing); }
API(void) igNewLine() { return ImGui::NewLine(); }
API(void) igSpacing() { return ImGui::Spacing(); }
API(void) igDummy(ImVec2 size) { return ImGui::Dummy(size); }
API(void) igIndent(float indent_w) { return ImGui::Indent(indent_w); }
API(void) igUnindent(float indent_w) { return ImGui::Unindent(indent_w); }
API(void) igBeginGroup() { return ImGui::BeginGroup(); }
API(void) igEndGroup() { return ImGui::EndGroup(); }
API(void) igAlignTextToFramePadding() { return ImGui::AlignTextToFramePadding(); }
API(float) igGetTextLineHeight() { return ImGui::GetTextLineHeight(); }
API(float) igGetTextLineHeightWithSpacing() { return ImGui::GetTextLineHeightWithSpacing(); }
API(float) igGetFrameHeight() { return ImGui::GetFrameHeight(); }
API(float) igGetFrameHeightWithSpacing() { return ImGui::GetFrameHeightWithSpacing(); }
API(void) igPushID_Str(const char* str_id) { return ImGui::PushID(str_id); }
API(void) igPushID_StrStr(const char* str_id_begin, const char* str_id_end) { return ImGui::PushID(str_id_begin, str_id_end); }
API(void) igPushID_Ptr(const void* ptr_id) { return ImGui::PushID(ptr_id); }
API(void) igPushID_Int(int int_id) { return ImGui::PushID(int_id); }
API(void) igPopID() { return ImGui::PopID(); }
API(ImGuiID) igGetID_Str(const char* str_id) { return ImGui::GetID(str_id); }
API(ImGuiID) igGetID_StrStr(const char* str_id_begin, const char* str_id_end) { return ImGui::GetID(str_id_begin, str_id_end); }
API(ImGuiID) igGetID_Ptr(const void* ptr_id) { return ImGui::GetID(ptr_id); }
API(void) igTextUnformatted(const char* text, const char* text_end) { return ImGui::TextUnformatted(text, text_end); }
API(void) igText(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TextV(fmt, args); }
API(void) igTextV(const char* fmt, va_list args) { return ImGui::TextV(fmt, args); }
API(void) igTextColored(ImVec4 col, const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TextColoredV(col, fmt, args); }
API(void) igTextColoredV(ImVec4 col, const char* fmt, va_list args) { return ImGui::TextColoredV(col, fmt, args); }
API(void) igTextDisabled(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TextDisabledV(fmt, args); }
API(void) igTextDisabledV(const char* fmt, va_list args) { return ImGui::TextDisabledV(fmt, args); }
API(void) igTextWrapped(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TextWrappedV(fmt, args); }
API(void) igTextWrappedV(const char* fmt, va_list args) { return ImGui::TextWrappedV(fmt, args); }
API(void) igLabelText(const char* label, const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::LabelTextV(label, fmt, args); }
API(void) igLabelTextV(const char* label, const char* fmt, va_list args) { return ImGui::LabelTextV(label, fmt, args); }
API(void) igBulletText(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::BulletTextV(fmt, args); }
API(void) igBulletTextV(const char* fmt, va_list args) { return ImGui::BulletTextV(fmt, args); }
API(void) igSeparatorText(const char* label) { return ImGui::SeparatorText(label); }
API(bool) igButton(const char* label, ImVec2 size) { return ImGui::Button(label, size); }
API(bool) igSmallButton(const char* label) { return ImGui::SmallButton(label); }
API(bool) igInvisibleButton(const char* str_id, ImVec2 size, ImGuiButtonFlags flags) { return ImGui::InvisibleButton(str_id, size, flags); }
API(bool) igArrowButton(const char* str_id, ImGuiDir dir) { return ImGui::ArrowButton(str_id, dir); }
API(bool) igCheckbox(const char* label, bool* v) { return ImGui::Checkbox(label, v); }
API(bool) igCheckboxFlags_IntPtr(const char* label, int* flags, int flags_value) { return ImGui::CheckboxFlags(label, flags, flags_value); }
API(bool) igCheckboxFlags_UintPtr(const char* label, unsigned int* flags, unsigned int flags_value) { return ImGui::CheckboxFlags(label, flags, flags_value); }
API(bool) igRadioButton_Bool(const char* label, bool active) { return ImGui::RadioButton(label, active); }
API(bool) igRadioButton_IntPtr(const char* label, int* v, int v_button) { return ImGui::RadioButton(label, v, v_button); }
API(void) igProgressBar(float fraction, ImVec2 size_arg, const char* overlay) { return ImGui::ProgressBar(fraction, size_arg, overlay); }
API(void) igBullet() { return ImGui::Bullet(); }
API(bool) igImageButton(const char* str_id, void* tex_ref, ImVec2 image_size, ImVec2 uv0, ImVec2 uv1, ImVec4 bg_col, ImVec4 tint_col) { return ImGui::ImageButton(str_id, Texture(tex_ref), image_size, uv0, uv1, bg_col, tint_col); }
API(bool) igBeginCombo(const char* label, const char* preview_value, ImGuiComboFlags flags) { return ImGui::BeginCombo(label, preview_value, flags); }
API(void) igEndCombo() { return ImGui::EndCombo(); }
API(bool) igCombo_Str_arr(const char* label, int* current_item, const char* const items[], int items_count, int popup_max_height_in_items) { return ImGui::Combo(label, current_item, items, items_count, popup_max_height_in_items); }
API(bool) igCombo_Str(const char* label, int* current_item, const char* items_separated_by_zeros, int popup_max_height_in_items) { return ImGui::Combo(label, current_item, items_separated_by_zeros, popup_max_height_in_items); }
API(bool) igCombo_FnStrPtr(const char* label, int* current_item, const char* (*getter)(void* user_data, int idx), void* user_data, int items_count, int popup_max_height_in_items) { return ImGui::Combo(label, current_item, getter, user_data, items_count, popup_max_height_in_items); }
API(bool) igDragFloat(const char* label, float* v, float v_speed, float v_min, float v_max, const char* format, int flags) { return ImGui::DragFloat(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragFloat2(const char* label, float v[2], float v_speed, float v_min, float v_max, const char* format, int flags) { return ImGui::DragFloat2(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragFloat3(const char* label, float v[3], float v_speed, float v_min, float v_max, const char* format, int flags) { return ImGui::DragFloat3(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragFloat4(const char* label, float v[4], float v_speed, float v_min, float v_max, const char* format, int flags) { return ImGui::DragFloat4(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragFloatRange2(const char* label, float* v_current_min, float* v_current_max, float v_speed, float v_min, float v_max, const char* format, const char* format_max, int flags) { return ImGui::DragFloatRange2(label, v_current_min, v_current_max, v_speed, v_min, v_max, format, format_max, OldSliderFlags(flags)); }
API(bool) igDragInt(const char* label, int* v, float v_speed, int v_min, int v_max, const char* format, int flags) { return ImGui::DragInt(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragInt2(const char* label, int v[2], float v_speed, int v_min, int v_max, const char* format, int flags) { return ImGui::DragInt2(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragInt3(const char* label, int v[3], float v_speed, int v_min, int v_max, const char* format, int flags) { return ImGui::DragInt3(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragInt4(const char* label, int v[4], float v_speed, int v_min, int v_max, const char* format, int flags) { return ImGui::DragInt4(label, v, v_speed, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igDragIntRange2(const char* label, int* v_current_min, int* v_current_max, float v_speed, int v_min, int v_max, const char* format, const char* format_max, int flags) { return ImGui::DragIntRange2(label, v_current_min, v_current_max, v_speed, v_min, v_max, format, format_max, OldSliderFlags(flags)); }
API(bool) igDragScalar(const char* label, ImGuiDataType data_type, void* p_data, float v_speed, const void* p_min, const void* p_max, const char* format, int flags) { return ImGui::DragScalar(label, data_type, p_data, v_speed, p_min, p_max, format, OldSliderFlags(flags)); }
API(bool) igDragScalarN(const char* label, ImGuiDataType data_type, void* p_data, int components, float v_speed, const void* p_min, const void* p_max, const char* format, int flags) { return ImGui::DragScalarN(label, data_type, p_data, components, v_speed, p_min, p_max, format, OldSliderFlags(flags)); }
API(bool) igSliderFloat(const char* label, float* v, float v_min, float v_max, const char* format, int flags) { return ImGui::SliderFloat(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderFloat2(const char* label, float v[2], float v_min, float v_max, const char* format, int flags) { return ImGui::SliderFloat2(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderFloat3(const char* label, float v[3], float v_min, float v_max, const char* format, int flags) { return ImGui::SliderFloat3(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderFloat4(const char* label, float v[4], float v_min, float v_max, const char* format, int flags) { return ImGui::SliderFloat4(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderAngle(const char* label, float* v_rad, float v_degrees_min, float v_degrees_max, const char* format, int flags) { return ImGui::SliderAngle(label, v_rad, v_degrees_min, v_degrees_max, format, OldSliderFlags(flags)); }
API(bool) igSliderInt(const char* label, int* v, int v_min, int v_max, const char* format, int flags) { return ImGui::SliderInt(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderInt2(const char* label, int v[2], int v_min, int v_max, const char* format, int flags) { return ImGui::SliderInt2(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderInt3(const char* label, int v[3], int v_min, int v_max, const char* format, int flags) { return ImGui::SliderInt3(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderInt4(const char* label, int v[4], int v_min, int v_max, const char* format, int flags) { return ImGui::SliderInt4(label, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igSliderScalar(const char* label, ImGuiDataType data_type, void* p_data, const void* p_min, const void* p_max, const char* format, int flags) { return ImGui::SliderScalar(label, data_type, p_data, p_min, p_max, format, OldSliderFlags(flags)); }
API(bool) igSliderScalarN(const char* label, ImGuiDataType data_type, void* p_data, int components, const void* p_min, const void* p_max, const char* format, int flags) { return ImGui::SliderScalarN(label, data_type, p_data, components, p_min, p_max, format, OldSliderFlags(flags)); }
API(bool) igVSliderFloat(const char* label, ImVec2 size, float* v, float v_min, float v_max, const char* format, int flags) { return ImGui::VSliderFloat(label, size, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igVSliderInt(const char* label, ImVec2 size, int* v, int v_min, int v_max, const char* format, int flags) { return ImGui::VSliderInt(label, size, v, v_min, v_max, format, OldSliderFlags(flags)); }
API(bool) igVSliderScalar(const char* label, ImVec2 size, ImGuiDataType data_type, void* p_data, const void* p_min, const void* p_max, const char* format, int flags) { return ImGui::VSliderScalar(label, size, data_type, p_data, p_min, p_max, format, OldSliderFlags(flags)); }
API(bool) igInputText(const char* label, char* buf, size_t buf_size, int flags, ImGuiInputTextCallback callback, void* user_data) { return ImGui::InputText(label, buf, buf_size, OldInputTextFlags(flags), callback, user_data); }
API(bool) igInputTextMultiline(const char* label, char* buf, size_t buf_size, ImVec2 size, int flags, ImGuiInputTextCallback callback, void* user_data) { return ImGui::InputTextMultiline(label, buf, buf_size, size, OldInputTextFlags(flags), callback, user_data); }
API(bool) igInputTextWithHint(const char* label, const char* hint, char* buf, size_t buf_size, int flags, ImGuiInputTextCallback callback, void* user_data) { return ImGui::InputTextWithHint(label, hint, buf, buf_size, OldInputTextFlags(flags), callback, user_data); }
API(bool) igInputFloat(const char* label, float* v, float step, float step_fast, const char* format, int flags) { return ImGui::InputFloat(label, v, step, step_fast, format, OldInputTextFlags(flags)); }
API(bool) igInputFloat2(const char* label, float v[2], const char* format, int flags) { return ImGui::InputFloat2(label, v, format, OldInputTextFlags(flags)); }
API(bool) igInputFloat3(const char* label, float v[3], const char* format, int flags) { return ImGui::InputFloat3(label, v, format, OldInputTextFlags(flags)); }
API(bool) igInputFloat4(const char* label, float v[4], const char* format, int flags) { return ImGui::InputFloat4(label, v, format, OldInputTextFlags(flags)); }
API(bool) igInputInt(const char* label, int* v, int step, int step_fast, int flags) { return ImGui::InputInt(label, v, step, step_fast, OldInputTextFlags(flags)); }
API(bool) igInputInt2(const char* label, int v[2], int flags) { return ImGui::InputInt2(label, v, OldInputTextFlags(flags)); }
API(bool) igInputInt3(const char* label, int v[3], int flags) { return ImGui::InputInt3(label, v, OldInputTextFlags(flags)); }
API(bool) igInputInt4(const char* label, int v[4], int flags) { return ImGui::InputInt4(label, v, OldInputTextFlags(flags)); }
API(bool) igInputDouble(const char* label, double* v, double step, double step_fast, const char* format, int flags) { return ImGui::InputDouble(label, v, step, step_fast, format, OldInputTextFlags(flags)); }
API(bool) igInputScalar(const char* label, ImGuiDataType data_type, void* p_data, const void* p_step, const void* p_step_fast, const char* format, int flags) { return ImGui::InputScalar(label, data_type, p_data, p_step, p_step_fast, format, OldInputTextFlags(flags)); }
API(bool) igInputScalarN(const char* label, ImGuiDataType data_type, void* p_data, int components, const void* p_step, const void* p_step_fast, const char* format, int flags) { return ImGui::InputScalarN(label, data_type, p_data, components, p_step, p_step_fast, format, OldInputTextFlags(flags)); }
API(bool) igColorEdit3(const char* label, float col[3], int flags) { return ImGui::ColorEdit3(label, col, OldColorEditFlags(flags)); }
API(bool) igColorEdit4(const char* label, float col[4], int flags) { return ImGui::ColorEdit4(label, col, OldColorEditFlags(flags)); }
API(bool) igColorPicker3(const char* label, float col[3], int flags) { return ImGui::ColorPicker3(label, col, OldColorEditFlags(flags)); }
API(bool) igColorPicker4(const char* label, float col[4], int flags, const float* ref_col) { return ImGui::ColorPicker4(label, col, OldColorEditFlags(flags), ref_col); }
API(bool) igColorButton(const char* desc_id, ImVec4 col, int flags, ImVec2 size) { return ImGui::ColorButton(desc_id, col, OldColorEditFlags(flags), size); }
API(void) igSetColorEditOptions(int flags) { return ImGui::SetColorEditOptions(OldColorEditFlags(flags)); }
API(bool) igTreeNode_Str(const char* label) { return ImGui::TreeNode(label); }
API(bool) igTreeNode_StrStr(const char* str_id, const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TreeNodeV(str_id, fmt, args); }
API(bool) igTreeNode_Ptr(const void* ptr_id, const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TreeNodeV(ptr_id, fmt, args); }
API(bool) igTreeNodeV_Str(const char* str_id, const char* fmt, va_list args) { return ImGui::TreeNodeV(str_id, fmt, args); }
API(bool) igTreeNodeV_Ptr(const void* ptr_id, const char* fmt, va_list args) { return ImGui::TreeNodeV(ptr_id, fmt, args); }
API(bool) igTreeNodeEx_Str(const char* label, int flags) { return ImGui::TreeNodeEx(label, OldTreeNodeFlags(flags)); }
API(bool) igTreeNodeEx_StrStr(const char* str_id, int flags, const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TreeNodeExV(str_id, OldTreeNodeFlags(flags), fmt, args); }
API(bool) igTreeNodeEx_Ptr(const void* ptr_id, int flags, const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::TreeNodeExV(ptr_id, OldTreeNodeFlags(flags), fmt, args); }
API(bool) igTreeNodeExV_Str(const char* str_id, int flags, const char* fmt, va_list args) { return ImGui::TreeNodeExV(str_id, OldTreeNodeFlags(flags), fmt, args); }
API(bool) igTreeNodeExV_Ptr(const void* ptr_id, int flags, const char* fmt, va_list args) { return ImGui::TreeNodeExV(ptr_id, OldTreeNodeFlags(flags), fmt, args); }
API(void) igTreePush_Str(const char* str_id) { return ImGui::TreePush(str_id); }
API(void) igTreePush_Ptr(const void* ptr_id) { return ImGui::TreePush(ptr_id); }
API(void) igTreePop() { return ImGui::TreePop(); }
API(float) igGetTreeNodeToLabelSpacing() { return ImGui::GetTreeNodeToLabelSpacing(); }
API(bool) igCollapsingHeader_TreeNodeFlags(const char* label, int flags) { return ImGui::CollapsingHeader(label, OldTreeNodeFlags(flags)); }
API(bool) igCollapsingHeader_BoolPtr(const char* label, bool* p_visible, int flags) { return ImGui::CollapsingHeader(label, p_visible, OldTreeNodeFlags(flags)); }
API(void) igSetNextItemOpen(bool is_open, ImGuiCond cond) { return ImGui::SetNextItemOpen(is_open, cond); }
API(bool) igSelectable_Bool(const char* label, bool selected, ImGuiSelectableFlags flags, ImVec2 size) { return ImGui::Selectable(label, selected, flags, size); }
API(bool) igSelectable_BoolPtr(const char* label, bool* p_selected, ImGuiSelectableFlags flags, ImVec2 size) { return ImGui::Selectable(label, p_selected, flags, size); }
API(void) igSetNextItemSelectionUserData(ImGuiSelectionUserData selection_user_data) { return ImGui::SetNextItemSelectionUserData(selection_user_data); }
API(bool) igIsItemToggledSelection() { return ImGui::IsItemToggledSelection(); }
API(bool) igBeginListBox(const char* label, ImVec2 size) { return ImGui::BeginListBox(label, size); }
API(void) igEndListBox() { return ImGui::EndListBox(); }
API(bool) igListBox_Str_arr(const char* label, int* current_item, const char* const items[], int items_count, int height_in_items) { return ImGui::ListBox(label, current_item, items, items_count, height_in_items); }
API(bool) igListBox_FnStrPtr(const char* label, int* current_item, const char* (*getter)(void* user_data, int idx), void* user_data, int items_count, int height_in_items) { return ImGui::ListBox(label, current_item, getter, user_data, items_count, height_in_items); }
API(void) igPlotLines_FloatPtr(const char* label, const float* values, int values_count, int values_offset, const char* overlay_text, float scale_min, float scale_max, ImVec2 graph_size, int stride) { return ImGui::PlotLines(label, values, values_count, values_offset, overlay_text, scale_min, scale_max, graph_size, stride); }
API(void) igPlotLines_FnFloatPtr(const char* label, float(*values_getter)(void* data, int idx), void* data, int values_count, int values_offset, const char* overlay_text, float scale_min, float scale_max, ImVec2 graph_size) { return ImGui::PlotLines(label, values_getter, data, values_count, values_offset, overlay_text, scale_min, scale_max, graph_size); }
API(void) igPlotHistogram_FloatPtr(const char* label, const float* values, int values_count, int values_offset, const char* overlay_text, float scale_min, float scale_max, ImVec2 graph_size, int stride) { return ImGui::PlotHistogram(label, values, values_count, values_offset, overlay_text, scale_min, scale_max, graph_size, stride); }
API(void) igPlotHistogram_FnFloatPtr(const char* label, float (*values_getter)(void* data, int idx), void* data, int values_count, int values_offset, const char* overlay_text, float scale_min, float scale_max, ImVec2 graph_size) { return ImGui::PlotHistogram(label, values_getter, data, values_count, values_offset, overlay_text, scale_min, scale_max, graph_size); }
API(void) igValue_Bool(const char* prefix, bool b) { return ImGui::Value(prefix, b); }
API(void) igValue_Int(const char* prefix, int v) { return ImGui::Value(prefix, v); }
API(void) igValue_Uint(const char* prefix, unsigned int v) { return ImGui::Value(prefix, v); }
API(void) igValue_Float(const char* prefix, float v, const char* float_format) { return ImGui::Value(prefix, v, float_format); }
API(bool) igBeginMenuBar() { return ImGui::BeginMenuBar(); }
API(void) igEndMenuBar() { return ImGui::EndMenuBar(); }
API(bool) igBeginMainMenuBar() { return ImGui::BeginMainMenuBar(); }
API(void) igEndMainMenuBar() { return ImGui::EndMainMenuBar(); }
API(bool) igBeginMenu(const char* label, bool enabled) { return ImGui::BeginMenu(label, enabled); }
API(void) igEndMenu() { return ImGui::EndMenu(); }
API(bool) igMenuItem_Bool(const char* label, const char* shortcut, bool selected, bool enabled) { return ImGui::MenuItem(label, shortcut, selected, enabled); }
API(bool) igMenuItem_BoolPtr(const char* label, const char* shortcut, bool* p_selected, bool enabled) { return ImGui::MenuItem(label, shortcut, p_selected, enabled); }
API(bool) igBeginTooltip() { return ImGui::BeginTooltip(); }
API(void) igEndTooltip() { return ImGui::EndTooltip(); }
API(void) igSetTooltip(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::SetTooltipV(fmt, args); }
API(void) igSetTooltipV(const char* fmt, va_list args) { return ImGui::SetTooltipV(fmt, args); }
API(bool) igBeginItemTooltip() { return ImGui::BeginItemTooltip(); }
API(void) igSetItemTooltip(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::SetItemTooltipV(fmt, args); }
API(void) igSetItemTooltipV(const char* fmt, va_list args) { return ImGui::SetItemTooltipV(fmt, args); }
API(bool) igBeginPopup(const char* str_id, int flags) { return ImGui::BeginPopup(str_id, OldWindowFlags(flags)); }
API(bool) igBeginPopupModal(const char* name, bool* p_open, int flags) { return ImGui::BeginPopupModal(name, p_open, OldWindowFlags(flags)); }
API(void) igEndPopup() { return ImGui::EndPopup(); }
API(void) igOpenPopup_Str(const char* str_id, int popup_flags) { return ImGui::OpenPopup(str_id, OldPopupFlags(popup_flags)); }
API(void) igOpenPopup_ID(ImGuiID id, int popup_flags) { return ImGui::OpenPopup(id, OldPopupFlags(popup_flags)); }
API(void) igOpenPopupOnItemClick(const char* str_id, int popup_flags) { return ImGui::OpenPopupOnItemClick(str_id, OldPopupFlags(popup_flags)); }
API(void) igCloseCurrentPopup() { return ImGui::CloseCurrentPopup(); }
API(bool) igBeginPopupContextItem(const char* str_id, int popup_flags) { return ImGui::BeginPopupContextItem(str_id, OldPopupFlags(popup_flags)); }
API(bool) igBeginPopupContextWindow(const char* str_id, int popup_flags) { return ImGui::BeginPopupContextWindow(str_id, OldPopupFlags(popup_flags)); }
API(bool) igBeginPopupContextVoid(const char* str_id, int popup_flags) { return ImGui::BeginPopupContextVoid(str_id, OldPopupFlags(popup_flags)); }
API(bool) igIsPopupOpen_Str(const char* str_id, int flags) { return ImGui::IsPopupOpen(str_id, OldPopupFlags(flags)); }
API(bool) igBeginTable(const char* str_id, int columns, ImGuiTableFlags flags, ImVec2 outer_size, float inner_width) { return ImGui::BeginTable(str_id, columns, flags, outer_size, inner_width); }
API(void) igEndTable() { return ImGui::EndTable(); }
API(void) igTableNextRow(ImGuiTableRowFlags row_flags, float min_row_height) { return ImGui::TableNextRow(row_flags, min_row_height); }
API(bool) igTableNextColumn() { return ImGui::TableNextColumn(); }
API(bool) igTableSetColumnIndex(int column_n) { return ImGui::TableSetColumnIndex(column_n); }
API(void) igTableSetupColumn(const char* label, ImGuiTableColumnFlags flags, float init_width_or_weight, ImGuiID user_id) { return ImGui::TableSetupColumn(label, flags, init_width_or_weight, user_id); }
API(void) igTableSetupScrollFreeze(int cols, int rows) { return ImGui::TableSetupScrollFreeze(cols, rows); }
API(void) igTableHeader(const char* label) { return ImGui::TableHeader(label); }
API(void) igTableHeadersRow() { return ImGui::TableHeadersRow(); }
API(void) igTableAngledHeadersRow() { return ImGui::TableAngledHeadersRow(); }
API(ImGuiTableSortSpecs*) igTableGetSortSpecs() { return ImGui::TableGetSortSpecs(); }
API(int) igTableGetColumnCount() { return ImGui::TableGetColumnCount(); }
API(int) igTableGetColumnIndex() { return ImGui::TableGetColumnIndex(); }
API(int) igTableGetRowIndex() { return ImGui::TableGetRowIndex(); }
API(const char*) igTableGetColumnName_Int(int column_n) { return ImGui::TableGetColumnName(column_n); }
API(ImGuiTableColumnFlags) igTableGetColumnFlags(int column_n) { return ImGui::TableGetColumnFlags(column_n); }
API(void) igTableSetColumnEnabled(int column_n, bool v) { return ImGui::TableSetColumnEnabled(column_n, v); }
API(int) igTableGetHoveredColumn() { return ImGui::TableGetHoveredColumn(); }
API(void) igTableSetBgColor(ImGuiTableBgTarget target, ImU32 color, int column_n) { return ImGui::TableSetBgColor(target, color, column_n); }
API(void) igColumns(int count, const char* id, bool borders) { return ImGui::Columns(count, id, borders); }
API(void) igNextColumn() { return ImGui::NextColumn(); }
API(int) igGetColumnIndex() { return ImGui::GetColumnIndex(); }
API(float) igGetColumnWidth(int column_index) { return ImGui::GetColumnWidth(column_index); }
API(void) igSetColumnWidth(int column_index, float width) { return ImGui::SetColumnWidth(column_index, width); }
API(float) igGetColumnOffset(int column_index) { return ImGui::GetColumnOffset(column_index); }
API(void) igSetColumnOffset(int column_index, float offset_x) { return ImGui::SetColumnOffset(column_index, offset_x); }
API(int) igGetColumnsCount() { return ImGui::GetColumnsCount(); }
API(bool) igBeginTabBar(const char* str_id, int flags) { return ImGui::BeginTabBar(str_id, OldTabBarFlags(flags)); }
API(void) igEndTabBar() { return ImGui::EndTabBar(); }
API(bool) igBeginTabItem(const char* label, bool* p_open, ImGuiTabItemFlags flags) { return ImGui::BeginTabItem(label, p_open, flags); }
API(void) igEndTabItem() { return ImGui::EndTabItem(); }
API(bool) igTabItemButton(const char* label, ImGuiTabItemFlags flags) { return ImGui::TabItemButton(label, flags); }
API(void) igSetTabItemClosed(const char* tab_or_docked_window_label) { return ImGui::SetTabItemClosed(tab_or_docked_window_label); }
API(void) igLogToTTY(int auto_open_depth) { return ImGui::LogToTTY(auto_open_depth); }
API(void) igLogToClipboard(int auto_open_depth) { return ImGui::LogToClipboard(auto_open_depth); }
API(void) igLogFinish() { return ImGui::LogFinish(); }
API(void) igLogButtons() { return ImGui::LogButtons(); }
API(void) igLogText(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::LogTextV(fmt, args); }
API(void) igLogTextV(const char* fmt, va_list args) { return ImGui::LogTextV(fmt, args); }
API(bool) igBeginDragDropSource(ImGuiDragDropFlags flags) { return ImGui::BeginDragDropSource(flags); }
API(bool) igSetDragDropPayload(const char* type, const void* data, size_t sz, ImGuiCond cond) { return ImGui::SetDragDropPayload(type, data, sz, cond); }
API(void) igEndDragDropSource() { return ImGui::EndDragDropSource(); }
API(bool) igBeginDragDropTarget() { return ImGui::BeginDragDropTarget(); }
API(const ImGuiPayload*) igAcceptDragDropPayload(const char* type, ImGuiDragDropFlags flags) { return ImGui::AcceptDragDropPayload(type, flags); }
API(void) igEndDragDropTarget() { return ImGui::EndDragDropTarget(); }
API(const ImGuiPayload*) igGetDragDropPayload() { return ImGui::GetDragDropPayload(); }
API(void) igBeginDisabled(bool disabled) { return ImGui::BeginDisabled(disabled); }
API(void) igEndDisabled() { return ImGui::EndDisabled(); }
API(void) igPushClipRect(ImVec2 clip_rect_min, ImVec2 clip_rect_max, bool intersect_with_current_clip_rect) { return ImGui::PushClipRect(clip_rect_min, clip_rect_max, intersect_with_current_clip_rect); }
API(void) igPopClipRect() { return ImGui::PopClipRect(); }
API(void) igSetItemDefaultFocus() { return ImGui::SetItemDefaultFocus(); }
API(void) igSetKeyboardFocusHere(int offset) { return ImGui::SetKeyboardFocusHere(offset); }
API(void) igSetNextItemAllowOverlap() { return ImGui::SetNextItemAllowOverlap(); }
API(bool) igIsItemHovered(ImGuiHoveredFlags flags) { return ImGui::IsItemHovered(flags); }
API(bool) igIsItemActive() { return ImGui::IsItemActive(); }
API(bool) igIsItemFocused() { return ImGui::IsItemFocused(); }
API(bool) igIsItemClicked(ImGuiMouseButton mouse_button) { return ImGui::IsItemClicked(mouse_button); }
API(bool) igIsItemVisible() { return ImGui::IsItemVisible(); }
API(bool) igIsItemEdited() { return ImGui::IsItemEdited(); }
API(bool) igIsItemActivated() { return ImGui::IsItemActivated(); }
API(bool) igIsItemDeactivated() { return ImGui::IsItemDeactivated(); }
API(bool) igIsItemDeactivatedAfterEdit() { return ImGui::IsItemDeactivatedAfterEdit(); }
API(bool) igIsItemToggledOpen() { return ImGui::IsItemToggledOpen(); }
API(bool) igIsAnyItemHovered() { return ImGui::IsAnyItemHovered(); }
API(bool) igIsAnyItemActive() { return ImGui::IsAnyItemActive(); }
API(bool) igIsAnyItemFocused() { return ImGui::IsAnyItemFocused(); }
API(ImGuiID) igGetItemID() { return ImGui::GetItemID(); }
API(void) igGetItemRectMin(ImVec2* out) { *out = ImGui::GetItemRectMin(); }
API(void) igGetItemRectMax(ImVec2* out) { *out = ImGui::GetItemRectMax(); }
API(void) igGetItemRectSize(ImVec2* out) { *out = ImGui::GetItemRectSize(); }
API(ImGuiItemFlags) igGetItemFlags() { return ImGui::GetItemFlags(); }
API(ImDrawList*) igGetBackgroundDrawList_Nil() { return ImGui::GetBackgroundDrawList(); }
API(ImDrawList*) igGetForegroundDrawList_Nil() { return ImGui::GetForegroundDrawList(); }
API(bool) igIsRectVisible_Nil(ImVec2 size) { return ImGui::IsRectVisible(size); }
API(bool) igIsRectVisible_Vec2(ImVec2 rect_min, ImVec2 rect_max) { return ImGui::IsRectVisible(rect_min, rect_max); }
API(double) igGetTime() { return ImGui::GetTime(); }
API(int) igGetFrameCount() { return ImGui::GetFrameCount(); }
API(ImDrawListSharedData*) igGetDrawListSharedData() { return ImGui::GetDrawListSharedData(); }
API(const char*) igGetStyleColorName(int idx) { return ImGui::GetStyleColorName(OldCol(idx)); }
API(void) igSetStateStorage(ImGuiStorage* storage) { return ImGui::SetStateStorage(storage); }
API(ImGuiStorage*) igGetStateStorage() { return ImGui::GetStateStorage(); }
API(void) igCalcTextSize(ImVec2* out, const char* text, const char* text_end, bool hide_text_after_double_hash, float wrap_width) { *out = ImGui::CalcTextSize(text, text_end, hide_text_after_double_hash, wrap_width); }
API(void) igColorConvertU32ToFloat4(ImVec4* out, ImU32 in) { *out = ImGui::ColorConvertU32ToFloat4(in); }
API(ImU32) igColorConvertFloat4ToU32(ImVec4 in) { return ImGui::ColorConvertFloat4ToU32(in); }
API(void) igColorConvertRGBtoHSV(float r, float g, float b, float* out_h, float* out_s, float* out_v) { return ImGui::ColorConvertRGBtoHSV(r, g, b, *out_h, *out_s, *out_v); }
API(void) igColorConvertHSVtoRGB(float h, float s, float v, float* out_r, float* out_g, float* out_b) { return ImGui::ColorConvertHSVtoRGB(h, s, v, *out_r, *out_g, *out_b); }
API(bool) igIsKeyDown_Nil(int key) { return ImGui::IsKeyDown(OldKey(key)); }
API(bool) igIsKeyPressed_Bool(int key, bool repeat) { return ImGui::IsKeyPressed(OldKey(key), repeat); }
API(bool) igIsKeyReleased_Nil(int key) { return ImGui::IsKeyReleased(OldKey(key)); }
API(bool) igIsKeyChordPressed_Nil(int key_chord) { return ImGui::IsKeyChordPressed(OldKeyChord(key_chord)); }
API(int) igGetKeyPressedAmount(int key, float repeat_delay, float rate) { return ImGui::GetKeyPressedAmount(OldKey(key), repeat_delay, rate); }
API(const char*) igGetKeyName(int key) { return ImGui::GetKeyName(OldKey(key)); }
API(void) igSetNextFrameWantCaptureKeyboard(bool want_capture_keyboard) { return ImGui::SetNextFrameWantCaptureKeyboard(want_capture_keyboard); }
API(bool) igShortcut_Nil(int key_chord, int flags) { return ImGui::Shortcut(OldKeyChord(key_chord), OldInputFlags(flags)); }
API(void) igSetNextItemShortcut(int key_chord, int flags) { return ImGui::SetNextItemShortcut(OldKeyChord(key_chord), OldInputFlags(flags)); }
API(void) igSetItemKeyOwner(int key) { return ImGui::SetItemKeyOwner(OldKey(key)); }
API(bool) igIsMouseDown_Nil(ImGuiMouseButton button) { return ImGui::IsMouseDown(button); }
API(bool) igIsMouseClicked_Bool(ImGuiMouseButton button, bool repeat) { return ImGui::IsMouseClicked(button, repeat); }
API(bool) igIsMouseReleased_Nil(ImGuiMouseButton button) { return ImGui::IsMouseReleased(button); }
API(bool) igIsMouseDoubleClicked_Nil(ImGuiMouseButton button) { return ImGui::IsMouseDoubleClicked(button); }
API(int) igGetMouseClickedCount(ImGuiMouseButton button) { return ImGui::GetMouseClickedCount(button); }
API(bool) igIsMouseHoveringRect(ImVec2 r_min, ImVec2 r_max, bool clip) { return ImGui::IsMouseHoveringRect(r_min, r_max, clip); }
API(bool) igIsMousePosValid(const ImVec2* mouse_pos) { return ImGui::IsMousePosValid(mouse_pos); }
API(bool) igIsAnyMouseDown() { return ImGui::IsAnyMouseDown(); }
API(void) igGetMousePos(ImVec2* out) { *out = ImGui::GetMousePos(); }
API(void) igGetMousePosOnOpeningCurrentPopup(ImVec2* out) { *out = ImGui::GetMousePosOnOpeningCurrentPopup(); }
API(bool) igIsMouseDragging(ImGuiMouseButton button, float lock_threshold) { return ImGui::IsMouseDragging(button, lock_threshold); }
API(void) igGetMouseDragDelta(ImVec2* out, ImGuiMouseButton button, float lock_threshold) { *out = ImGui::GetMouseDragDelta(button, lock_threshold); }
API(void) igResetMouseDragDelta(ImGuiMouseButton button) { return ImGui::ResetMouseDragDelta(button); }
API(ImGuiMouseCursor) igGetMouseCursor() { return ImGui::GetMouseCursor(); }
API(void) igSetMouseCursor(int cursor_type) { return ImGui::SetMouseCursor(OldMouseCursor(cursor_type)); }
API(void) igSetNextFrameWantCaptureMouse(bool want_capture_mouse) { return ImGui::SetNextFrameWantCaptureMouse(want_capture_mouse); }
API(const char*) igGetClipboardText() { return ImGui::GetClipboardText(); }
API(void) igSetClipboardText(const char* text) { return ImGui::SetClipboardText(text); }
API(void) igDebugTextEncoding(const char* text) { return ImGui::DebugTextEncoding(text); }
API(void) igDebugFlashStyleColor(int idx) { return ImGui::DebugFlashStyleColor(OldCol(idx)); }
API(void) igDebugStartItemPicker() { return ImGui::DebugStartItemPicker(); }
API(void) igDebugLog(const char* fmt, ...) { va_list args; va_start(args, fmt); Finally end{[&] { va_end(args); }}; return ImGui::DebugLogV(fmt, args); }
API(void) igDebugLogV(const char* fmt, va_list args) { return ImGui::DebugLogV(fmt, args); }
API(void) igGetAllocatorFunctions(ImGuiMemAllocFunc* p_alloc_func, ImGuiMemFreeFunc* p_free_func, void** p_user_data) { return ImGui::GetAllocatorFunctions(p_alloc_func, p_free_func, p_user_data); }
API(void*) igMemAlloc(size_t size) { return ImGui::MemAlloc(size); }
API(void) igMemFree(void* ptr) { return ImGui::MemFree(ptr); }
API(void) ImDrawList_PushClipRect(ImDrawList* self, ImVec2 clip_rect_min, ImVec2 clip_rect_max, bool intersect_with_current_clip_rect) { return self->PushClipRect(clip_rect_min, clip_rect_max, intersect_with_current_clip_rect); }
API(void) ImDrawList_PushClipRectFullScreen(ImDrawList* self) { return self->PushClipRectFullScreen(); }
API(void) ImDrawList_PopClipRect(ImDrawList* self) { return self->PopClipRect(); }
API(void) ImDrawList_GetClipRectMin(ImVec2* out, ImDrawList* self) { *out = self->GetClipRectMin(); }
API(void) ImDrawList_GetClipRectMax(ImVec2* out, ImDrawList* self) { *out = self->GetClipRectMax(); }
API(void) ImDrawList_AddLine(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImU32 col, float thickness) { return self->AddLine(p1, p2, col, thickness); }
API(void) ImDrawList_AddRect(ImDrawList* self, ImVec2 p_min, ImVec2 p_max, ImU32 col, float rounding, ImDrawFlags flags, float thickness) { return self->AddRect(p_min, p_max, col, rounding, flags, thickness); }
API(void) ImDrawList_AddRectFilled(ImDrawList* self, ImVec2 p_min, ImVec2 p_max, ImU32 col, float rounding, ImDrawFlags flags) { return self->AddRectFilled(p_min, p_max, col, rounding, flags); }
API(void) ImDrawList_AddRectFilledMultiColor(ImDrawList* self, ImVec2 p_min, ImVec2 p_max, ImU32 col_upr_left, ImU32 col_upr_right, ImU32 col_bot_right, ImU32 col_bot_left) { return self->AddRectFilledMultiColor(p_min, p_max, col_upr_left, col_upr_right, col_bot_right, col_bot_left); }
API(void) ImDrawList_AddQuad(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImVec2 p4, ImU32 col, float thickness) { return self->AddQuad(p1, p2, p3, p4, col, thickness); }
API(void) ImDrawList_AddQuadFilled(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImVec2 p4, ImU32 col) { return self->AddQuadFilled(p1, p2, p3, p4, col); }
API(void) ImDrawList_AddTriangle(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImU32 col, float thickness) { return self->AddTriangle(p1, p2, p3, col, thickness); }
API(void) ImDrawList_AddTriangleFilled(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImU32 col) { return self->AddTriangleFilled(p1, p2, p3, col); }
API(void) ImDrawList_AddCircle(ImDrawList* self, ImVec2 center, float radius, ImU32 col, int num_segments, float thickness) { return self->AddCircle(center, radius, col, num_segments, thickness); }
API(void) ImDrawList_AddCircleFilled(ImDrawList* self, ImVec2 center, float radius, ImU32 col, int num_segments) { return self->AddCircleFilled(center, radius, col, num_segments); }
API(void) ImDrawList_AddNgon(ImDrawList* self, ImVec2 center, float radius, ImU32 col, int num_segments, float thickness) { return self->AddNgon(center, radius, col, num_segments, thickness); }
API(void) ImDrawList_AddNgonFilled(ImDrawList* self, ImVec2 center, float radius, ImU32 col, int num_segments) { return self->AddNgonFilled(center, radius, col, num_segments); }
API(void) ImDrawList_AddEllipse(ImDrawList* self, ImVec2 center, ImVec2 radius, ImU32 col, float rot, int num_segments, float thickness) { return self->AddEllipse(center, radius, col, rot, num_segments, thickness); }
API(void) ImDrawList_AddEllipseFilled(ImDrawList* self, ImVec2 center, ImVec2 radius, ImU32 col, float rot, int num_segments) { return self->AddEllipseFilled(center, radius, col, rot, num_segments); }
API(void) ImDrawList_AddText_Vec2(ImDrawList* self, ImVec2 pos, ImU32 col, const char* text_begin, const char* text_end) { return self->AddText(pos, col, text_begin, text_end); }
API(void) ImDrawList_AddText_FontPtr(ImDrawList* self, ImFont* font, float font_size, ImVec2 pos, ImU32 col, const char* text_begin, const char* text_end, float wrap_width, const ImVec4* cpu_fine_clip_rect) { return self->AddText(font, font_size, pos, col, text_begin, text_end, wrap_width, cpu_fine_clip_rect); }
API(void) ImDrawList_AddBezierCubic(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImVec2 p4, ImU32 col, float thickness, int num_segments) { return self->AddBezierCubic(p1, p2, p3, p4, col, thickness, num_segments); }
API(void) ImDrawList_AddBezierQuadratic(ImDrawList* self, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImU32 col, float thickness, int num_segments) { return self->AddBezierQuadratic(p1, p2, p3, col, thickness, num_segments); }
API(void) ImDrawList_AddPolyline(ImDrawList* self, const ImVec2* points, int num_points, ImU32 col, ImDrawFlags flags, float thickness) { return self->AddPolyline(points, num_points, col, flags, thickness); }
API(void) ImDrawList_AddConvexPolyFilled(ImDrawList* self, const ImVec2* points, int num_points, ImU32 col) { return self->AddConvexPolyFilled(points, num_points, col); }
API(void) ImDrawList_AddConcavePolyFilled(ImDrawList* self, const ImVec2* points, int num_points, ImU32 col) { return self->AddConcavePolyFilled(points, num_points, col); }
API(void) ImDrawList_AddImage(ImDrawList* self, void* tex_ref, ImVec2 p_min, ImVec2 p_max, ImVec2 uv_min, ImVec2 uv_max, ImU32 col) { return self->AddImage(Texture(tex_ref), p_min, p_max, uv_min, uv_max, col); }
API(void) ImDrawList_AddImageQuad(ImDrawList* self, void* tex_ref, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImVec2 p4, ImVec2 uv1, ImVec2 uv2, ImVec2 uv3, ImVec2 uv4, ImU32 col) { return self->AddImageQuad(Texture(tex_ref), p1, p2, p3, p4, uv1, uv2, uv3, uv4, col); }
API(void) ImDrawList_AddImageRounded(ImDrawList* self, void* tex_ref, ImVec2 p_min, ImVec2 p_max, ImVec2 uv_min, ImVec2 uv_max, ImU32 col, float rounding, ImDrawFlags flags) { return self->AddImageRounded(Texture(tex_ref), p_min, p_max, uv_min, uv_max, col, rounding, flags); }
API(void) ImDrawList_PathClear(ImDrawList* self) { return self->PathClear(); }
API(void) ImDrawList_PathLineTo(ImDrawList* self, ImVec2 pos) { return self->PathLineTo(pos); }
API(void) ImDrawList_PathLineToMergeDuplicate(ImDrawList* self, ImVec2 pos) { return self->PathLineToMergeDuplicate(pos); }
API(void) ImDrawList_PathFillConvex(ImDrawList* self, ImU32 col) { return self->PathFillConvex(col); }
API(void) ImDrawList_PathFillConcave(ImDrawList* self, ImU32 col) { return self->PathFillConcave(col); }
API(void) ImDrawList_PathStroke(ImDrawList* self, ImU32 col, ImDrawFlags flags, float thickness) { return self->PathStroke(col, flags, thickness); }
API(void) ImDrawList_PathArcTo(ImDrawList* self, ImVec2 center, float radius, float a_min, float a_max, int num_segments) { return self->PathArcTo(center, radius, a_min, a_max, num_segments); }
API(void) ImDrawList_PathArcToFast(ImDrawList* self, ImVec2 center, float radius, int a_min_of_12, int a_max_of_12) { return self->PathArcToFast(center, radius, a_min_of_12, a_max_of_12); }
API(void) ImDrawList_PathEllipticalArcTo(ImDrawList* self, ImVec2 center, ImVec2 radius, float rot, float a_min, float a_max, int num_segments) { return self->PathEllipticalArcTo(center, radius, rot, a_min, a_max, num_segments); }
API(void) ImDrawList_PathBezierCubicCurveTo(ImDrawList* self, ImVec2 p2, ImVec2 p3, ImVec2 p4, int num_segments) { return self->PathBezierCubicCurveTo(p2, p3, p4, num_segments); }
API(void) ImDrawList_PathBezierQuadraticCurveTo(ImDrawList* self, ImVec2 p2, ImVec2 p3, int num_segments) { return self->PathBezierQuadraticCurveTo(p2, p3, num_segments); }
API(void) ImDrawList_PathRect(ImDrawList* self, ImVec2 rect_min, ImVec2 rect_max, float rounding, ImDrawFlags flags) { return self->PathRect(rect_min, rect_max, rounding, flags); }
API(void) ImDrawList_AddDrawCmd(ImDrawList* self) { return self->AddDrawCmd(); }
API(ImDrawList*) ImDrawList_CloneOutput(ImDrawList* self) { return self->CloneOutput(); }
API(void) ImDrawList_ChannelsSplit(ImDrawList* self, int count) { return self->ChannelsSplit(count); }
API(void) ImDrawList_ChannelsMerge(ImDrawList* self) { return self->ChannelsMerge(); }
API(void) ImDrawList_ChannelsSetCurrent(ImDrawList* self, int n) { return self->ChannelsSetCurrent(n); }
API(void) ImDrawList_PrimReserve(ImDrawList* self, int idx_count, int vtx_count) { return self->PrimReserve(idx_count, vtx_count); }
API(void) ImDrawList_PrimUnreserve(ImDrawList* self, int idx_count, int vtx_count) { return self->PrimUnreserve(idx_count, vtx_count); }
API(void) ImDrawList_PrimRect(ImDrawList* self, ImVec2 a, ImVec2 b, ImU32 col) { return self->PrimRect(a, b, col); }
API(void) ImDrawList_PrimRectUV(ImDrawList* self, ImVec2 a, ImVec2 b, ImVec2 uv_a, ImVec2 uv_b, ImU32 col) { return self->PrimRectUV(a, b, uv_a, uv_b, col); }
API(void) ImDrawList_PrimQuadUV(ImDrawList* self, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImVec2 uv_a, ImVec2 uv_b, ImVec2 uv_c, ImVec2 uv_d, ImU32 col) { return self->PrimQuadUV(a, b, c, d, uv_a, uv_b, uv_c, uv_d, col); }
API(void) ImDrawList_PrimWriteVtx(ImDrawList* self, ImVec2 pos, ImVec2 uv, ImU32 col) { return self->PrimWriteVtx(pos, uv, col); }
API(void) ImDrawList_PrimWriteIdx(ImDrawList* self, ImDrawIdx idx) { return self->PrimWriteIdx(idx); }
API(void) ImDrawList_PrimVtx(ImDrawList* self, ImVec2 pos, ImVec2 uv, ImU32 col) { return self->PrimVtx(pos, uv, col); }
API(void) ImDrawList_PushTextureID(ImDrawList* self, void* tex_ref) { return self->PushTextureID(Texture(tex_ref)); }
API(void) ImDrawList_PopTextureID(ImDrawList* self) { return self->PopTextureID(); }
API(void) ImDrawList__ResetForNewFrame(ImDrawList* self) { return self->_ResetForNewFrame(); }
API(void) ImDrawList__ClearFreeMemory(ImDrawList* self) { return self->_ClearFreeMemory(); }
API(void) ImDrawList__PopUnusedDrawCmd(ImDrawList* self) { return self->_PopUnusedDrawCmd(); }
API(void) ImDrawList__TryMergeDrawCmds(ImDrawList* self) { return self->_TryMergeDrawCmds(); }
API(void) ImDrawList__OnChangedClipRect(ImDrawList* self) { return self->_OnChangedClipRect(); }
API(void) ImDrawList__OnChangedVtxOffset(ImDrawList* self) { return self->_OnChangedVtxOffset(); }
API(int) ImDrawList__CalcCircleAutoSegmentCount(ImDrawList* self, float radius) { return self->_CalcCircleAutoSegmentCount(radius); }
API(void) ImDrawList__PathArcToFastEx(ImDrawList* self, ImVec2 center, float radius, int a_min_sample, int a_max_sample, int a_step) { return self->_PathArcToFastEx(center, radius, a_min_sample, a_max_sample, a_step); }
API(void) ImDrawList__PathArcToN(ImDrawList* self, ImVec2 center, float radius, float a_min, float a_max, int num_segments) { return self->_PathArcToN(center, radius, a_min, a_max, num_segments); }
STUB(ImBitVector_Clear)
STUB(ImBitVector_ClearBit)
STUB(ImBitVector_Create)
STUB(ImBitVector_SetBit)
STUB(ImBitVector_TestBit)
STUB(ImColor_SetHSV)
STUB(ImDrawCmd_GetTexID)
STUB(ImDrawCmd_ImDrawCmd)
STUB(ImDrawCmd_destroy)
STUB(ImDrawDataBuilder_ImDrawDataBuilder)
STUB(ImDrawDataBuilder_destroy)
STUB(ImDrawData_AddDrawList)
STUB(ImDrawData_Clear)
STUB(ImDrawData_DeIndexAllBuffers)
STUB(ImDrawData_ImDrawData)
STUB(ImDrawData_ScaleClipRects)
STUB(ImDrawData_destroy)
STUB(ImDrawListSharedData_ImDrawListSharedData)
STUB(ImDrawListSharedData_SetCircleTessellationMaxError)
STUB(ImDrawListSharedData_destroy)
STUB(ImDrawListSplitter_Clear)
STUB(ImDrawListSplitter_ClearFreeMemory)
STUB(ImDrawListSplitter_ImDrawListSplitter)
STUB(ImDrawListSplitter_Merge)
STUB(ImDrawListSplitter_SetCurrentChannel)
STUB(ImDrawListSplitter_Split)
STUB(ImDrawListSplitter_destroy)
STUB(ImDrawList_AddCallback)
STUB(ImDrawList_ImDrawList)
STUB(ImDrawList__OnChangedTextureID)
STUB(ImDrawList_destroy)
STUB(ImFontAtlasCustomRect_ImFontAtlasCustomRect)
STUB(ImFontAtlasCustomRect_IsPacked)
STUB(ImFontAtlasCustomRect_destroy)
STUB(ImFontAtlas_AddCustomRectFontGlyph)
STUB(ImFontAtlas_AddCustomRectRegular)
STUB(ImFontAtlas_AddFont)
STUB(ImFontAtlas_AddFontDefault)
STUB(ImFontAtlas_AddFontFromFileTTF)
STUB(ImFontAtlas_AddFontFromMemoryCompressedBase85TTF)
STUB(ImFontAtlas_AddFontFromMemoryCompressedTTF)
STUB(ImFontAtlas_AddFontFromMemoryTTF)
STUB(ImFontAtlas_Build)
STUB(ImFontAtlas_CalcCustomRectUV)
STUB(ImFontAtlas_Clear)
STUB(ImFontAtlas_ClearFonts)
STUB(ImFontAtlas_ClearInputData)
STUB(ImFontAtlas_ClearTexData)
STUB(ImFontAtlas_GetCustomRectByIndex)
STUB(ImFontAtlas_GetGlyphRangesChineseFull)
STUB(ImFontAtlas_GetGlyphRangesChineseSimplifiedCommon)
STUB(ImFontAtlas_GetGlyphRangesCyrillic)
STUB(ImFontAtlas_GetGlyphRangesDefault)
STUB(ImFontAtlas_GetGlyphRangesGreek)
STUB(ImFontAtlas_GetGlyphRangesJapanese)
STUB(ImFontAtlas_GetGlyphRangesKorean)
STUB(ImFontAtlas_GetGlyphRangesThai)
STUB(ImFontAtlas_GetGlyphRangesVietnamese)
STUB(ImFontAtlas_GetMouseCursorTexData)
STUB(ImFontAtlas_GetTexDataAsAlpha8)
STUB(ImFontAtlas_GetTexDataAsRGBA32)
STUB(ImFontAtlas_ImFontAtlas)
STUB(ImFontAtlas_IsBuilt)
STUB(ImFontAtlas_SetTexID)
STUB(ImFontAtlas_destroy)
STUB(ImFontConfig_ImFontConfig)
STUB(ImFontConfig_destroy)
STUB(ImFontGlyphRangesBuilder_AddChar)
STUB(ImFontGlyphRangesBuilder_AddRanges)
STUB(ImFontGlyphRangesBuilder_AddText)
STUB(ImFontGlyphRangesBuilder_BuildRanges)
STUB(ImFontGlyphRangesBuilder_Clear)
STUB(ImFontGlyphRangesBuilder_GetBit)
STUB(ImFontGlyphRangesBuilder_ImFontGlyphRangesBuilder)
STUB(ImFontGlyphRangesBuilder_SetBit)
STUB(ImFontGlyphRangesBuilder_destroy)
STUB(ImFont_AddGlyph)
STUB(ImFont_AddRemapChar)
STUB(ImFont_BuildLookupTable)
STUB(ImFont_CalcWordWrapPositionA)
STUB(ImFont_ClearOutputData)
STUB(ImFont_FindGlyph)
STUB(ImFont_FindGlyphNoFallback)
STUB(ImFont_GetCharAdvance)
STUB(ImFont_GetDebugName)
STUB(ImFont_GrowIndex)
STUB(ImFont_ImFont)
STUB(ImFont_IsGlyphRangeUnused)
STUB(ImFont_IsLoaded)
STUB(ImFont_RenderChar)
STUB(ImFont_RenderText)
STUB(ImFont_SetGlyphVisible)
STUB(ImFont_destroy)
STUB(ImGuiComboPreviewData_ImGuiComboPreviewData)
STUB(ImGuiComboPreviewData_destroy)
STUB(ImGuiContextHook_ImGuiContextHook)
STUB(ImGuiContextHook_destroy)
STUB(ImGuiContext_ImGuiContext)
STUB(ImGuiContext_destroy)
STUB(ImGuiDataVarInfo_GetVarPtr)
STUB(ImGuiDebugAllocInfo_ImGuiDebugAllocInfo)
STUB(ImGuiDebugAllocInfo_destroy)
STUB(ImGuiDockContext_ImGuiDockContext)
STUB(ImGuiDockContext_destroy)
STUB(ImGuiDockNode_ImGuiDockNode)
STUB(ImGuiDockNode_IsCentralNode)
STUB(ImGuiDockNode_IsDockSpace)
STUB(ImGuiDockNode_IsEmpty)
STUB(ImGuiDockNode_IsFloatingNode)
STUB(ImGuiDockNode_IsHiddenTabBar)
STUB(ImGuiDockNode_IsLeafNode)
STUB(ImGuiDockNode_IsNoTabBar)
STUB(ImGuiDockNode_IsRootNode)
STUB(ImGuiDockNode_IsSplitNode)
STUB(ImGuiDockNode_Rect)
STUB(ImGuiDockNode_SetLocalFlags)
STUB(ImGuiDockNode_UpdateMergedFlags)
STUB(ImGuiDockNode_destroy)
STUB(ImGuiIDStackTool_ImGuiIDStackTool)
STUB(ImGuiIDStackTool_destroy)
STUB(ImGuiIO_AddFocusEvent)
STUB(ImGuiIO_AddInputCharacter)
STUB(ImGuiIO_AddInputCharacterUTF16)
STUB(ImGuiIO_AddInputCharactersUTF8)
STUB(ImGuiIO_AddKeyAnalogEvent)
STUB(ImGuiIO_AddKeyEvent)
STUB(ImGuiIO_AddMouseButtonEvent)
STUB(ImGuiIO_AddMousePosEvent)
STUB(ImGuiIO_AddMouseSourceEvent)
STUB(ImGuiIO_AddMouseViewportEvent)
STUB(ImGuiIO_AddMouseWheelEvent)
STUB(ImGuiIO_ClearEventsQueue)
STUB(ImGuiIO_ClearInputKeys)
STUB(ImGuiIO_ImGuiIO)
STUB(ImGuiIO_SetAppAcceptingEvents)
STUB(ImGuiIO_SetKeyEventNativeData)
STUB(ImGuiIO_destroy)
STUB(ImGuiInputEvent_ImGuiInputEvent)
STUB(ImGuiInputEvent_destroy)
STUB(ImGuiInputTextCallbackData_ClearSelection)
STUB(ImGuiInputTextCallbackData_HasSelection)
STUB(ImGuiInputTextCallbackData_ImGuiInputTextCallbackData)
STUB(ImGuiInputTextCallbackData_SelectAll)
STUB(ImGuiInputTextCallbackData_destroy)
STUB(ImGuiInputTextDeactivatedState_ClearFreeMemory)
STUB(ImGuiInputTextDeactivatedState_ImGuiInputTextDeactivatedState)
STUB(ImGuiInputTextDeactivatedState_destroy)
STUB(ImGuiInputTextState_ClearFreeMemory)
STUB(ImGuiInputTextState_ClearSelection)
STUB(ImGuiInputTextState_ClearText)
STUB(ImGuiInputTextState_CursorAnimReset)
STUB(ImGuiInputTextState_CursorClamp)
STUB(ImGuiInputTextState_GetCursorPos)
STUB(ImGuiInputTextState_GetRedoAvailCount)
STUB(ImGuiInputTextState_GetSelectionEnd)
STUB(ImGuiInputTextState_GetSelectionStart)
STUB(ImGuiInputTextState_GetUndoAvailCount)
STUB(ImGuiInputTextState_HasSelection)
STUB(ImGuiInputTextState_ImGuiInputTextState)
STUB(ImGuiInputTextState_OnKeyPressed)
STUB(ImGuiInputTextState_ReloadUserBufAndKeepSelection)
STUB(ImGuiInputTextState_ReloadUserBufAndMoveToEnd)
STUB(ImGuiInputTextState_ReloadUserBufAndSelectAll)
STUB(ImGuiInputTextState_SelectAll)
STUB(ImGuiInputTextState_destroy)
STUB(ImGuiKeyOwnerData_ImGuiKeyOwnerData)
STUB(ImGuiKeyOwnerData_destroy)
STUB(ImGuiKeyRoutingData_ImGuiKeyRoutingData)
STUB(ImGuiKeyRoutingData_destroy)
STUB(ImGuiKeyRoutingTable_Clear)
STUB(ImGuiKeyRoutingTable_ImGuiKeyRoutingTable)
STUB(ImGuiKeyRoutingTable_destroy)
STUB(ImGuiLastItemData_ImGuiLastItemData)
STUB(ImGuiLastItemData_destroy)
STUB(ImGuiListClipperData_ImGuiListClipperData)
STUB(ImGuiListClipperData_Reset)
STUB(ImGuiListClipperData_destroy)
STUB(ImGuiListClipperRange_FromIndices)
STUB(ImGuiListClipperRange_FromPositions)
STUB(ImGuiMenuColumns_CalcNextTotalWidth)
STUB(ImGuiMenuColumns_DeclColumns)
STUB(ImGuiMenuColumns_ImGuiMenuColumns)
STUB(ImGuiMenuColumns_Update)
STUB(ImGuiMenuColumns_destroy)
STUB(ImGuiNavItemData_Clear)
STUB(ImGuiNavItemData_ImGuiNavItemData)
STUB(ImGuiNavItemData_destroy)
STUB(ImGuiNextItemData_ClearFlags)
STUB(ImGuiNextItemData_ImGuiNextItemData)
STUB(ImGuiNextItemData_destroy)
STUB(ImGuiNextWindowData_ClearFlags)
STUB(ImGuiNextWindowData_ImGuiNextWindowData)
STUB(ImGuiNextWindowData_destroy)
STUB(ImGuiOldColumnData_ImGuiOldColumnData)
STUB(ImGuiOldColumnData_destroy)
STUB(ImGuiOldColumns_ImGuiOldColumns)
STUB(ImGuiOldColumns_destroy)
STUB(ImGuiOnceUponAFrame_ImGuiOnceUponAFrame)
STUB(ImGuiOnceUponAFrame_destroy)
STUB(ImGuiPayload_Clear)
STUB(ImGuiPayload_ImGuiPayload)
STUB(ImGuiPayload_destroy)
STUB(ImGuiPlatformIO_ImGuiPlatformIO)
STUB(ImGuiPlatformIO_Set_Platform_GetWindowPos)
STUB(ImGuiPlatformIO_Set_Platform_GetWindowSize)
STUB(ImGuiPlatformIO_destroy)
STUB(ImGuiPlatformImeData_ImGuiPlatformImeData)
STUB(ImGuiPlatformImeData_destroy)
STUB(ImGuiPlatformMonitor_ImGuiPlatformMonitor)
STUB(ImGuiPlatformMonitor_destroy)
STUB(ImGuiPopupData_ImGuiPopupData)
STUB(ImGuiPopupData_destroy)
STUB(ImGuiPtrOrIndex_ImGuiPtrOrIndex_Int)
STUB(ImGuiPtrOrIndex_ImGuiPtrOrIndex_Ptr)
STUB(ImGuiPtrOrIndex_destroy)
STUB(ImGuiSettingsHandler_ImGuiSettingsHandler)
STUB(ImGuiSettingsHandler_destroy)
STUB(ImGuiStackLevelInfo_ImGuiStackLevelInfo)
STUB(ImGuiStackLevelInfo_destroy)
STUB(ImGuiStackSizes_CompareWithContextState)
STUB(ImGuiStackSizes_ImGuiStackSizes)
STUB(ImGuiStackSizes_SetToContextState)
STUB(ImGuiStackSizes_destroy)
STUB(ImGuiStoragePair_ImGuiStoragePair_Float)
STUB(ImGuiStoragePair_ImGuiStoragePair_Int)
STUB(ImGuiStoragePair_ImGuiStoragePair_Ptr)
STUB(ImGuiStoragePair_destroy)
STUB(ImGuiStorage_BuildSortByKey)
STUB(ImGuiStorage_GetBoolRef)
STUB(ImGuiStorage_GetFloatRef)
STUB(ImGuiStorage_GetIntRef)
STUB(ImGuiStorage_GetVoidPtrRef)
STUB(ImGuiStorage_SetAllInt)
STUB(ImGuiStyleMod_ImGuiStyleMod_Float)
STUB(ImGuiStyleMod_ImGuiStyleMod_Int)
STUB(ImGuiStyleMod_ImGuiStyleMod_Vec2)
STUB(ImGuiStyleMod_destroy)
STUB(ImGuiStyle_ImGuiStyle)
STUB(ImGuiStyle_ScaleAllSizes)
STUB(ImGuiStyle_destroy)
STUB(ImGuiTabBar_ImGuiTabBar)
STUB(ImGuiTabBar_destroy)
STUB(ImGuiTabItem_ImGuiTabItem)
STUB(ImGuiTabItem_destroy)
STUB(ImGuiTableColumnSettings_ImGuiTableColumnSettings)
STUB(ImGuiTableColumnSettings_destroy)
STUB(ImGuiTableColumnSortSpecs_ImGuiTableColumnSortSpecs)
STUB(ImGuiTableColumnSortSpecs_destroy)
STUB(ImGuiTableColumn_ImGuiTableColumn)
STUB(ImGuiTableColumn_destroy)
STUB(ImGuiTableInstanceData_ImGuiTableInstanceData)
STUB(ImGuiTableInstanceData_destroy)
STUB(ImGuiTableSettings_GetColumnSettings)
STUB(ImGuiTableSettings_ImGuiTableSettings)
STUB(ImGuiTableSettings_destroy)
STUB(ImGuiTableSortSpecs_ImGuiTableSortSpecs)
STUB(ImGuiTableSortSpecs_destroy)
STUB(ImGuiTableTempData_ImGuiTableTempData)
STUB(ImGuiTableTempData_destroy)
STUB(ImGuiTable_ImGuiTable)
STUB(ImGuiTable_destroy)
STUB(ImGuiTextBuffer_ImGuiTextBuffer)
STUB(ImGuiTextBuffer_append)
STUB(ImGuiTextBuffer_appendf)
STUB(ImGuiTextBuffer_appendfv)
STUB(ImGuiTextBuffer_begin)
STUB(ImGuiTextBuffer_c_str)
STUB(ImGuiTextBuffer_clear)
STUB(ImGuiTextBuffer_destroy)
STUB(ImGuiTextBuffer_empty)
STUB(ImGuiTextBuffer_end)
STUB(ImGuiTextBuffer_reserve)
STUB(ImGuiTextBuffer_size)
STUB(ImGuiTextIndex_append)
STUB(ImGuiTextIndex_clear)
STUB(ImGuiTextIndex_get_line_begin)
STUB(ImGuiTextIndex_get_line_end)
STUB(ImGuiTextIndex_size)
STUB(ImGuiTextRange_ImGuiTextRange_Nil)
STUB(ImGuiTextRange_ImGuiTextRange_Str)
STUB(ImGuiTextRange_destroy)
STUB(ImGuiTextRange_empty)
STUB(ImGuiTextRange_split)
STUB(ImGuiTypingSelectState_Clear)
STUB(ImGuiTypingSelectState_ImGuiTypingSelectState)
STUB(ImGuiTypingSelectState_destroy)
STUB(ImGuiViewportP_CalcWorkRectPos)
STUB(ImGuiViewportP_CalcWorkRectSize)
STUB(ImGuiViewportP_ClearRequestFlags)
STUB(ImGuiViewportP_GetBuildWorkRect)
STUB(ImGuiViewportP_GetMainRect)
STUB(ImGuiViewportP_GetWorkRect)
STUB(ImGuiViewportP_ImGuiViewportP)
STUB(ImGuiViewportP_UpdateWorkRect)
STUB(ImGuiViewportP_destroy)
STUB(ImGuiViewport_ImGuiViewport)
STUB(ImGuiViewport_destroy)
STUB(ImGuiWindowClass_ImGuiWindowClass)
STUB(ImGuiWindowClass_destroy)
STUB(ImGuiWindowSettings_GetName)
STUB(ImGuiWindowSettings_ImGuiWindowSettings)
STUB(ImGuiWindowSettings_destroy)
STUB(ImGuiWindow_CalcFontSize)
STUB(ImGuiWindow_GetIDFromRectangle)
STUB(ImGuiWindow_GetID_Int)
STUB(ImGuiWindow_GetID_Ptr)
STUB(ImGuiWindow_GetID_Str)
STUB(ImGuiWindow_ImGuiWindow)
STUB(ImGuiWindow_MenuBarRect)
STUB(ImGuiWindow_Rect)
STUB(ImGuiWindow_TitleBarRect)
STUB(ImGuiWindow_destroy)
STUB(ImRect_Add_Rect)
STUB(ImRect_Add_Vec2)
STUB(ImRect_ClipWith)
STUB(ImRect_ClipWithFull)
STUB(ImRect_ContainsWithPad)
STUB(ImRect_Contains_Rect)
STUB(ImRect_Contains_Vec2)
STUB(ImRect_Expand_Float)
STUB(ImRect_Expand_Vec2)
STUB(ImRect_Floor)
STUB(ImRect_GetArea)
STUB(ImRect_GetBL)
STUB(ImRect_GetBR)
STUB(ImRect_GetCenter)
STUB(ImRect_GetHeight)
STUB(ImRect_GetSize)
STUB(ImRect_GetTL)
STUB(ImRect_GetTR)
STUB(ImRect_GetWidth)
STUB(ImRect_ImRect_Float)
STUB(ImRect_ImRect_Nil)
STUB(ImRect_ImRect_Vec2)
STUB(ImRect_ImRect_Vec4)
STUB(ImRect_IsInverted)
STUB(ImRect_Overlaps)
STUB(ImRect_ToVec4)
STUB(ImRect_Translate)
STUB(ImRect_TranslateX)
STUB(ImRect_TranslateY)
STUB(ImRect_destroy)
STUB(ImVec1_ImVec1_Float)
STUB(ImVec1_ImVec1_Nil)
STUB(ImVec1_destroy)
STUB(ImVec2ih_ImVec2ih_Nil)
STUB(ImVec2ih_ImVec2ih_Vec2)
STUB(ImVec2ih_ImVec2ih_short)
STUB(ImVec2ih_destroy)
STUB(ImVector_ImWchar_Init)
STUB(ImVector_ImWchar_UnInit)
STUB(ImVector_ImWchar_create)
STUB(ImVector_ImWchar_destroy)
STUB(igActivateItemByID)
STUB(igAddContextHook)
STUB(igAddDrawListToDrawDataEx)
STUB(igAddSettingsHandler)
STUB(igArrowButtonEx)
STUB(igBeginChildEx)
STUB(igBeginColumns)
STUB(igBeginComboPopup)
STUB(igBeginComboPreview)
STUB(igBeginDisabledOverrideReenable)
STUB(igBeginDockableDragDropSource)
STUB(igBeginDockableDragDropTarget)
STUB(igBeginDocked)
STUB(igBeginDragDropTargetCustom)
STUB(igBeginMenuEx)
STUB(igBeginPopupEx)
STUB(igBeginTabBarEx)
STUB(igBeginTableEx)
STUB(igBeginTooltipEx)
STUB(igBeginTooltipHidden)
STUB(igBeginViewportSideBar)
STUB(igBringWindowToDisplayBack)
STUB(igBringWindowToDisplayBehind)
STUB(igBringWindowToDisplayFront)
STUB(igBringWindowToFocusFront)
STUB(igButtonBehavior)
STUB(igButtonEx)
STUB(igCalcItemSize)
STUB(igCalcRoundingFlagsForRectInRect)
STUB(igCalcTypematicRepeatAmount)
STUB(igCalcWindowNextAutoFitSize)
STUB(igCalcWrapWidthForPos)
STUB(igCallContextHooks)
STUB(igCheckboxFlags_S64Ptr)
STUB(igCheckboxFlags_U64Ptr)
STUB(igClearActiveID)
STUB(igClearDragDrop)
STUB(igClearIniSettings)
STUB(igClearWindowSettings)
STUB(igCloseButton)
STUB(igClosePopupToLevel)
STUB(igClosePopupsExceptModals)
STUB(igClosePopupsOverWindow)
STUB(igCollapseButton)
STUB(igColorEditOptionsPopup)
STUB(igColorPickerOptionsPopup)
STUB(igColorTooltip)
STUB(igConvertSingleModFlagToKey)
STUB(igCreateContext)
STUB(igCreateNewWindowSettings)
STUB(igDataTypeApplyFromText)
STUB(igDataTypeApplyOp)
STUB(igDataTypeClamp)
STUB(igDataTypeCompare)
STUB(igDataTypeFormatString)
STUB(igDataTypeGetInfo)
STUB(igDebugAllocHook)
STUB(igDebugBreakButton)
STUB(igDebugBreakButtonTooltip)
STUB(igDebugBreakClearData)
STUB(igDebugDrawCursorPos)
STUB(igDebugDrawItemRect)
STUB(igDebugDrawLineExtents)
STUB(igDebugHookIdInfo)
STUB(igDebugLocateItem)
STUB(igDebugLocateItemOnHover)
STUB(igDebugLocateItemResolveWithLastItem)
STUB(igDebugNodeColumns)
STUB(igDebugNodeDockNode)
STUB(igDebugNodeDrawCmdShowMeshAndBoundingBox)
STUB(igDebugNodeDrawList)
STUB(igDebugNodeFont)
STUB(igDebugNodeFontGlyph)
STUB(igDebugNodeInputTextState)
STUB(igDebugNodeStorage)
STUB(igDebugNodeTabBar)
STUB(igDebugNodeTable)
STUB(igDebugNodeTableSettings)
STUB(igDebugNodeTypingSelectState)
STUB(igDebugNodeViewport)
STUB(igDebugNodeWindow)
STUB(igDebugNodeWindowSettings)
STUB(igDebugNodeWindowsList)
STUB(igDebugNodeWindowsListByBeginStackParent)
STUB(igDebugRenderKeyboardPreview)
STUB(igDebugRenderViewportThumbnail)
STUB(igDebugTextUnformattedWithLocateItem)
STUB(igDestroyContext)
STUB(igDestroyPlatformWindow)
STUB(igDestroyPlatformWindows)
STUB(igDockBuilderAddNode)
STUB(igDockBuilderCopyDockSpace)
STUB(igDockBuilderCopyNode)
STUB(igDockBuilderCopyWindowSettings)
STUB(igDockBuilderDockWindow)
STUB(igDockBuilderFinish)
STUB(igDockBuilderGetCentralNode)
STUB(igDockBuilderGetNode)
STUB(igDockBuilderRemoveNode)
STUB(igDockBuilderRemoveNodeChildNodes)
STUB(igDockBuilderRemoveNodeDockedWindows)
STUB(igDockBuilderSetNodePos)
STUB(igDockBuilderSetNodeSize)
STUB(igDockBuilderSplitNode)
STUB(igDockContextCalcDropPosForDocking)
STUB(igDockContextClearNodes)
STUB(igDockContextEndFrame)
STUB(igDockContextFindNodeByID)
STUB(igDockContextGenNodeID)
STUB(igDockContextInitialize)
STUB(igDockContextNewFrameUpdateDocking)
STUB(igDockContextNewFrameUpdateUndocking)
STUB(igDockContextProcessUndockNode)
STUB(igDockContextProcessUndockWindow)
STUB(igDockContextQueueDock)
STUB(igDockContextQueueUndockNode)
STUB(igDockContextQueueUndockWindow)
STUB(igDockContextRebuildNodes)
STUB(igDockContextShutdown)
STUB(igDockNodeBeginAmendTabBar)
STUB(igDockNodeEndAmendTabBar)
STUB(igDockNodeGetDepth)
STUB(igDockNodeGetRootNode)
STUB(igDockNodeGetWindowMenuButtonId)
STUB(igDockNodeIsInHierarchyOf)
STUB(igDockNodeWindowMenuHandler_Default)
STUB(igDockSpace)
STUB(igDockSpaceOverViewport)
STUB(igDragBehavior)
STUB(igEndColumns)
STUB(igEndComboPreview)
STUB(igEndDisabledOverrideReenable)
STUB(igEndFrame)
STUB(igErrorCheckEndFrameRecover)
STUB(igErrorCheckEndWindowRecover)
STUB(igErrorCheckUsingSetCursorPosToExtendParentBoundaries)
STUB(igFindBestWindowPosForPopup)
STUB(igFindBestWindowPosForPopupEx)
STUB(igFindBlockingModal)
STUB(igFindBottomMostVisibleWindowWithinBeginStack)
STUB(igFindHoveredViewportFromPlatformWindowStack)
STUB(igFindHoveredWindowEx)
STUB(igFindOrCreateColumns)
STUB(igFindRenderedTextEnd)
STUB(igFindSettingsHandler)
STUB(igFindViewportByID)
STUB(igFindViewportByPlatformHandle)
STUB(igFindWindowByID)
STUB(igFindWindowByName)
STUB(igFindWindowDisplayIndex)
STUB(igFindWindowSettingsByID)
STUB(igFindWindowSettingsByWindow)
STUB(igFixupKeyChord)
STUB(igFocusItem)
STUB(igFocusTopMostWindowUnderOne)
STUB(igFocusWindow)
STUB(igGcAwakeTransientWindowBuffers)
STUB(igGcCompactTransientMiscBuffers)
STUB(igGcCompactTransientWindowBuffers)
STUB(igGetActiveID)
STUB(igGetColumnNormFromOffset)
STUB(igGetColumnOffsetFromNorm)
STUB(igGetColumnsID)
STUB(igGetContentRegionMaxAbs)
STUB(igGetCurrentFocusScope)
STUB(igGetCurrentTabBar)
STUB(igGetCurrentTable)
STUB(igGetCurrentWindow)
STUB(igGetCurrentWindowRead)
STUB(igGetDefaultFont)
STUB(igGetFocusID)
STUB(igGetForegroundDrawList_WindowPtr)
STUB(igGetHoveredID)
STUB(igGetIDWithSeed_Int)
STUB(igGetIDWithSeed_Str)
STUB(igGetInputTextState)
STUB(igGetItemStatusFlags)
STUB(igGetKeyChordName)
STUB(igGetKeyData_ContextPtr)
STUB(igGetKeyData_Key)
STUB(igGetKeyMagnitude2d)
STUB(igGetKeyOwner)
STUB(igGetKeyOwnerData)
STUB(igGetNavTweakPressedAmount)
STUB(igGetPlatformIO)
STUB(igGetPopupAllowedExtentRect)
STUB(igGetShortcutRoutingData)
STUB(igGetStyleVarInfo)
STUB(igGetTopMostAndVisiblePopupModal)
STUB(igGetTopMostPopupModal)
STUB(igGetTypematicRepeatRate)
STUB(igGetTypingSelectRequest)
STUB(igGetViewportPlatformMonitor)
STUB(igGetWindowAlwaysWantOwnTabBar)
STUB(igGetWindowDockID)
STUB(igGetWindowDockNode)
STUB(igGetWindowResizeBorderID)
STUB(igGetWindowResizeCornerID)
STUB(igGetWindowScrollbarID)
STUB(igGetWindowScrollbarRect)
STUB(igImAbs_Float)
STUB(igImAbs_Int)
STUB(igImAbs_double)
STUB(igImAlphaBlendColors)
STUB(igImBezierCubicCalc)
STUB(igImBezierCubicClosestPoint)
STUB(igImBezierCubicClosestPointCasteljau)
STUB(igImBezierQuadraticCalc)
STUB(igImBitArrayClearAllBits)
STUB(igImBitArrayClearBit)
STUB(igImBitArrayGetStorageSizeInBytes)
STUB(igImBitArraySetBit)
STUB(igImBitArraySetBitRange)
STUB(igImBitArrayTestBit)
STUB(igImCharIsBlankA)
STUB(igImCharIsBlankW)
STUB(igImClamp)
STUB(igImDot)
STUB(igImExponentialMovingAverage)
STUB(igImFileClose)
STUB(igImFileGetSize)
STUB(igImFileLoadToMemory)
STUB(igImFileOpen)
STUB(igImFileRead)
STUB(igImFileWrite)
STUB(igImFloor_Float)
STUB(igImFloor_Vec2)
STUB(igImFontAtlasBuildFinish)
STUB(igImFontAtlasBuildInit)
STUB(igImFontAtlasBuildMultiplyCalcLookupTable)
STUB(igImFontAtlasBuildMultiplyRectAlpha8)
STUB(igImFontAtlasBuildPackCustomRects)
STUB(igImFontAtlasBuildRender32bppRectFromString)
STUB(igImFontAtlasBuildRender8bppRectFromString)
STUB(igImFontAtlasBuildSetupFont)
STUB(igImFontAtlasGetBuilderForStbTruetype)
STUB(igImFontAtlasUpdateConfigDataPointers)
STUB(igImFormatString)
STUB(igImFormatStringToTempBuffer)
STUB(igImFormatStringToTempBufferV)
STUB(igImFormatStringV)
STUB(igImHashData)
STUB(igImHashStr)
STUB(igImInvLength)
STUB(igImIsFloatAboveGuaranteedIntegerPrecision)
STUB(igImIsPowerOfTwo_Int)
STUB(igImIsPowerOfTwo_U64)
STUB(igImLengthSqr_Vec2)
STUB(igImLengthSqr_Vec4)
STUB(igImLerp_Vec2Float)
STUB(igImLerp_Vec2Vec2)
STUB(igImLerp_Vec4)
STUB(igImLineClosestPoint)
STUB(igImLinearSweep)
STUB(igImLog_Float)
STUB(igImLog_double)
STUB(igImMax)
STUB(igImMin)
STUB(igImModPositive)
STUB(igImMul)
STUB(igImParseFormatFindEnd)
STUB(igImParseFormatFindStart)
STUB(igImParseFormatPrecision)
STUB(igImParseFormatSanitizeForPrinting)
STUB(igImParseFormatSanitizeForScanning)
STUB(igImParseFormatTrimDecorations)
STUB(igImPow_Float)
STUB(igImPow_double)
STUB(igImQsort)
STUB(igImRotate)
STUB(igImRsqrt_Float)
STUB(igImRsqrt_double)
STUB(igImSaturate)
STUB(igImSign_Float)
STUB(igImSign_double)
STUB(igImStrSkipBlank)
STUB(igImStrTrimBlanks)
STUB(igImStrbolW)
STUB(igImStrchrRange)
STUB(igImStrdup)
STUB(igImStrdupcpy)
STUB(igImStreolRange)
STUB(igImStricmp)
STUB(igImStristr)
STUB(igImStrlenW)
STUB(igImStrncpy)
STUB(igImStrnicmp)
STUB(igImTextCharFromUtf8)
STUB(igImTextCharToUtf8)
STUB(igImTextCountCharsFromUtf8)
STUB(igImTextCountLines)
STUB(igImTextCountUtf8BytesFromChar)
STUB(igImTextCountUtf8BytesFromStr)
STUB(igImTextFindPreviousUtf8Codepoint)
STUB(igImTextStrFromUtf8)
STUB(igImTextStrToUtf8)
STUB(igImToUpper)
STUB(igImTriangleArea)
STUB(igImTriangleBarycentricCoords)
STUB(igImTriangleClosestPoint)
STUB(igImTriangleContainsPoint)
STUB(igImTriangleIsClockwise)
STUB(igImTrunc_Float)
STUB(igImTrunc_Vec2)
STUB(igImUpperPowerOfTwo)
STUB(igImageButtonEx)
STUB(igInitialize)
STUB(igInputTextDeactivateHook)
STUB(igInputTextEx)
STUB(igIsActiveIdUsingNavDir)
STUB(igIsAliasKey)
STUB(igIsClippedEx)
STUB(igIsDragDropActive)
STUB(igIsDragDropPayloadBeingAccepted)
STUB(igIsGamepadKey)
STUB(igIsKeyChordPressed_InputFlags)
STUB(igIsKeyDown_ID)
STUB(igIsKeyPressed_InputFlags)
STUB(igIsKeyReleased_ID)
STUB(igIsKeyboardKey)
STUB(igIsLegacyKey)
STUB(igIsModKey)
STUB(igIsMouseClicked_InputFlags)
STUB(igIsMouseDoubleClicked_ID)
STUB(igIsMouseDown_ID)
STUB(igIsMouseDragPastThreshold)
STUB(igIsMouseKey)
STUB(igIsMouseReleased_ID)
STUB(igIsNamedKey)
STUB(igIsNamedKeyOrMod)
STUB(igIsPopupOpen_ID)
STUB(igIsWindowAbove)
STUB(igIsWindowChildOf)
STUB(igIsWindowContentHoverable)
STUB(igIsWindowDocked)
STUB(igIsWindowNavFocusable)
STUB(igIsWindowWithinBeginStackOf)
STUB(igItemAdd)
STUB(igItemHoverable)
STUB(igItemSize_Rect)
STUB(igKeepAliveID)
STUB(igLoadIniSettingsFromDisk)
STUB(igLoadIniSettingsFromMemory)
STUB(igLocalizeGetMsg)
STUB(igLocalizeRegisterEntries)
STUB(igLogBegin)
STUB(igLogRenderedText)
STUB(igLogSetNextTextDecoration)
STUB(igLogToBuffer)
STUB(igLogToFile)
STUB(igMarkIniSettingsDirty_Nil)
STUB(igMarkIniSettingsDirty_WindowPtr)
STUB(igMarkItemEdited)
STUB(igMenuItemEx)
STUB(igMouseButtonToKey)
STUB(igNavClearPreferredPosForAxis)
STUB(igNavHighlightActivated)
STUB(igNavInitRequestApplyResult)
STUB(igNavInitWindow)
STUB(igNavMoveRequestApplyResult)
STUB(igNavMoveRequestButNoResultYet)
STUB(igNavMoveRequestCancel)
STUB(igNavMoveRequestForward)
STUB(igNavMoveRequestResolveWithLastItem)
STUB(igNavMoveRequestResolveWithPastTreeNode)
STUB(igNavMoveRequestSubmit)
STUB(igNavMoveRequestTryWrapping)
STUB(igNavRestoreHighlightAfterMove)
STUB(igNavUpdateCurrentWindowIsScrollPushableX)
STUB(igNewFrame)
STUB(igOpenPopupEx)
STUB(igPlotEx)
STUB(igPopColumnsBackground)
STUB(igPopFocusScope)
STUB(igPushColumnClipRect)
STUB(igPushColumnsBackground)
STUB(igPushFocusScope)
STUB(igRemoveContextHook)
STUB(igRemoveSettingsHandler)
STUB(igRender)
STUB(igRenderArrow)
STUB(igRenderArrowDockMenu)
STUB(igRenderArrowPointingAt)
STUB(igRenderBullet)
STUB(igRenderCheckMark)
STUB(igRenderColorRectWithAlphaCheckerboard)
STUB(igRenderDragDropTargetRect)
STUB(igRenderFrame)
STUB(igRenderFrameBorder)
STUB(igRenderMouseCursor)
STUB(igRenderNavHighlight)
STUB(igRenderPlatformWindowsDefault)
STUB(igRenderRectFilledRangeH)
STUB(igRenderRectFilledWithHole)
STUB(igRenderText)
STUB(igRenderTextClipped)
STUB(igRenderTextClippedEx)
STUB(igRenderTextEllipsis)
STUB(igRenderTextWrapped)
STUB(igSaveIniSettingsToDisk)
STUB(igSaveIniSettingsToMemory)
STUB(igScaleWindowsInViewport)
STUB(igScrollToBringRectIntoView)
STUB(igScrollToItem)
STUB(igScrollToRect)
STUB(igScrollToRectEx)
STUB(igScrollbar)
STUB(igScrollbarEx)
STUB(igSeparatorTextEx)
STUB(igSetActiveID)
STUB(igSetActiveIdUsingAllKeyboardKeys)
STUB(igSetAllocatorFunctions)
STUB(igSetCurrentContext)
STUB(igSetCurrentFont)
STUB(igSetCurrentViewport)
STUB(igSetFocusID)
STUB(igSetHoveredID)
STUB(igSetKeyOwner)
STUB(igSetKeyOwnersForKeyChord)
STUB(igSetLastItemData)
STUB(igSetNavFocusScope)
STUB(igSetNavID)
STUB(igSetNavWindow)
STUB(igSetNextItemRefVal)
STUB(igSetNextWindowClass)
STUB(igSetNextWindowDockID)
STUB(igSetNextWindowRefreshPolicy)
STUB(igSetNextWindowViewport)
STUB(igSetScrollFromPosX_WindowPtr)
STUB(igSetScrollFromPosY_WindowPtr)
STUB(igSetScrollX_WindowPtr)
STUB(igSetScrollY_WindowPtr)
STUB(igSetShortcutRouting)
STUB(igSetWindowClipRectBeforeSetChannel)
STUB(igSetWindowCollapsed_WindowPtr)
STUB(igSetWindowDock)
STUB(igSetWindowHiddenAndSkipItemsForCurrentFrame)
STUB(igSetWindowHitTestHole)
STUB(igSetWindowParentWindowForFocusRoute)
STUB(igSetWindowPos_WindowPtr)
STUB(igSetWindowSize_WindowPtr)
STUB(igSetWindowViewport)
STUB(igShadeVertsLinearColorGradientKeepAlpha)
STUB(igShadeVertsLinearUV)
STUB(igShadeVertsTransformPos)
STUB(igShortcut_ID)
STUB(igShowAboutWindow)
STUB(igShowDebugLogWindow)
STUB(igShowDemoWindow)
STUB(igShowFontAtlas)
STUB(igShowFontSelector)
STUB(igShowIDStackToolWindow)
STUB(igShowMetricsWindow)
STUB(igShowStyleEditor)
STUB(igShowStyleSelector)
STUB(igShowUserGuide)
STUB(igShrinkWidths)
STUB(igShutdown)
STUB(igSliderBehavior)
STUB(igSplitterBehavior)
STUB(igStartMouseMovingWindow)
STUB(igStartMouseMovingWindowOrNode)
STUB(igStyleColorsClassic)
STUB(igStyleColorsDark)
STUB(igStyleColorsLight)
STUB(igTabBarAddTab)
STUB(igTabBarCloseTab)
STUB(igTabBarFindMostRecentlySelectedTabForActiveWindow)
STUB(igTabBarFindTabByID)
STUB(igTabBarFindTabByOrder)
STUB(igTabBarGetCurrentTab)
STUB(igTabBarGetTabName)
STUB(igTabBarGetTabOrder)
STUB(igTabBarProcessReorder)
STUB(igTabBarQueueFocus)
STUB(igTabBarQueueReorder)
STUB(igTabBarQueueReorderFromMousePos)
STUB(igTabBarRemoveTab)
STUB(igTabItemBackground)
STUB(igTabItemCalcSize_Str)
STUB(igTabItemCalcSize_WindowPtr)
STUB(igTabItemEx)
STUB(igTabItemLabelAndCloseButton)
STUB(igTableAngledHeadersRowEx)
STUB(igTableBeginApplyRequests)
STUB(igTableBeginCell)
STUB(igTableBeginContextMenuPopup)
STUB(igTableBeginInitMemory)
STUB(igTableBeginRow)
STUB(igTableDrawBorders)
STUB(igTableDrawDefaultContextMenu)
STUB(igTableEndCell)
STUB(igTableEndRow)
STUB(igTableFindByID)
STUB(igTableFixColumnSortDirection)
STUB(igTableGcCompactSettings)
STUB(igTableGcCompactTransientBuffers_TablePtr)
STUB(igTableGcCompactTransientBuffers_TableTempDataPtr)
STUB(igTableGetBoundSettings)
STUB(igTableGetCellBgRect)
STUB(igTableGetColumnName_TablePtr)
STUB(igTableGetColumnNextSortDirection)
STUB(igTableGetColumnResizeID)
STUB(igTableGetColumnWidthAuto)
STUB(igTableGetHeaderAngledMaxLabelWidth)
STUB(igTableGetHeaderRowHeight)
STUB(igTableGetHoveredRow)
STUB(igTableGetInstanceData)
STUB(igTableGetInstanceID)
STUB(igTableGetMaxColumnWidth)
STUB(igTableLoadSettings)
STUB(igTableMergeDrawChannels)
STUB(igTableOpenContextMenu)
STUB(igTablePopBackgroundChannel)
STUB(igTablePushBackgroundChannel)
STUB(igTableRemove)
STUB(igTableResetSettings)
STUB(igTableSaveSettings)
STUB(igTableSetColumnSortDirection)
STUB(igTableSetColumnWidth)
STUB(igTableSetColumnWidthAutoAll)
STUB(igTableSetColumnWidthAutoSingle)
STUB(igTableSettingsAddSettingsHandler)
STUB(igTableSettingsCreate)
STUB(igTableSettingsFindByID)
STUB(igTableSetupDrawChannels)
STUB(igTableSortSpecsBuild)
STUB(igTableSortSpecsSanitize)
STUB(igTableUpdateBorders)
STUB(igTableUpdateColumnsWeightFromWidth)
STUB(igTableUpdateLayout)
STUB(igTeleportMousePos)
STUB(igTempInputIsActive)
STUB(igTempInputScalar)
STUB(igTempInputText)
STUB(igTestKeyOwner)
STUB(igTestShortcutRouting)
STUB(igTranslateWindowsInViewport)
STUB(igTreeNodeBehavior)
STUB(igTreeNodeSetOpen)
STUB(igTreeNodeUpdateNextOpen)
STUB(igTypingSelectFindBestLeadingMatch)
STUB(igTypingSelectFindMatch)
STUB(igTypingSelectFindNextSingleCharMatch)
STUB(igUpdateHoveredWindowAndCaptureFlags)
STUB(igUpdateInputEvents)
STUB(igUpdateMouseMovingWindowEndFrame)
STUB(igUpdateMouseMovingWindowNewFrame)
STUB(igUpdatePlatformWindows)
STUB(igUpdateWindowParentAndRootLinks)
STUB(igUpdateWindowSkipRefresh)
STUB(igWindowPosRelToAbs)
STUB(igWindowRectAbsToRel)
STUB(igWindowRectRelToAbs)
