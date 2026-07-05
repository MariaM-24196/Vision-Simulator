# README

\----- RO -----

Cum se rulează aplicația: Mai întâi se rulează partea de C++ (Visual Studio 2022), apoi cea de Python (VS Code sau PyCharm)

În Visual Studio 2022

* Selectează ”Open a project or solution”
* Selectează fișierul VisionSimulator.sln
* Selectează Build - Rebuild Solution
* Selectează Debug - Start Debugging pentru a rula partea de C++

În VS Code

Trebuie instalate extensiile pentru Python din meniul de extensii

* Instalează Python 3.14.4 de pe site-ul oficial Python
* Apasă combinația de taste CTRL + SHIFT + P
* Alege ”Python: Select Interpreter”
* Alege interpretorul pentru Python 3.14.4
* Selectează File - Open File
* Alege fișierul vision_ui.py
* Rulează fișierul dând click pe săgeata din dreapta-sus (una din opțiunile Run Code sau Run Python File)

În PyCharm

* Instalează Python 3.14.4 de pe site-ul oficial Python
* Opțional, poți instala Miniconda3
* Selectează File - Open File
* Alege fișierul vision_ui.py
* Rulează fișierul dând click pe săgeata verde din dreapta-sus

Atenție: În cazul în care nu se folosește Miniconda, dacă bibliotecile incluse nu funcționează, se pot instala din terminalul PyCharm/VSCode:

* Apasă combinația de taste CTRL + SHIFT + ` sau ALT + F12 (sau selectează View - Tool Windows - terminal)
* În terminal se introduc comenzi de tipul ”pip install pyside6” pentru instalarea librăriilor lipsă

\----------

\----- ENG -----

How to run the application: First run the C++ part (Visual Studio 2022), then the Python part (VS Code or PyCharm)

In Visual Studio 2022

* Select “Open a project or solution”
* Select the VisionSimulator.sln file
* Select Build - Rebuild Solution
* Select Debug - Start Debugging to run the C++ part

In VS Code

* You must install the Python extensions from the extensions menu
* Install Python 3.14.4 from the official Python website
* Press the CTRL + SHIFT + P key combination
* Select “Python: Select Interpreter”
* Select the interpreter for Python 3.14.4
* Select File - Open File
* Select the vision_ui.py file
* Run the file by clicking the arrow in the top-right corner (one of the Run Code or Run Python File options)

In PyCharm

* Install Python 3.14.4 from the official Python website
* Optionally, you can install Miniconda3
* Select File - Open File
* Select the vision_ui.py file
* Run the file by clicking the green arrow in the top-right corner

Note: If you are not using Miniconda and the included libraries do not work, you can install them from the PyCharm/VSCode terminal:

* Press the CTRL + SHIFT + ` or ALT + F12 key combination (or select View - Tool Windows - Terminal)
* In the terminal, enter commands such as “pip install pyside6” to install the missing libraries

\---------
