#include "TextEditor.h"

#include <string>
int main()
{
    TextEditor editor;
    editor.SetText("int answer = 42;");
    return editor.GetText() == "int answer = 42;\n" ? 0 : 1;
}
