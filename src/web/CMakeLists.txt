qt_add_executable(editor main.cpp ../gui/Views.cpp ../gui/MuseEngraving.h ../gui/StaffRhythm.cpp)
target_link_libraries(editor PRIVATE mt_score Qt6::Widgets Qt6::Svg)
qt_add_resources(editor "music" PREFIX "/" BASE "../gui" FILES ../gui/Leland.otf ../gui/Leland-LICENSE.txt)
set_property(TARGET editor PROPERTY QT_WASM_EXTRA_EXPORTED_METHODS "UTF8ToString,stringToNewUTF8")
