# Personal Finance Manager (C++)

A simple console-based personal finance management system written in modern C++ using Object-Oriented Programming principles.

## 💡 Features

- Add income and expenses
- List all transactions
- Calculate and display current balance
- Persist data to file (`data.txt`, created on first save and not tracked by git)
- Load saved data on startup

## 📁 Project Structure

```
personal-finance-manager/
├── include/                # Header files
│   ├── Transaction.h
│   └── FinanceManager.h
├── src/                    # Source files
│   ├── Transaction.cpp
│   └── FinanceManager.cpp
├── main.cpp                # Entry point
├── LICENSE                 # MIT license
├── README.md               # Project description
└── .vscode/tasks.json      # VS Code build configuration
```

## 🛠️ Build Instructions (MSYS2 / Windows)

1. Open **MSYS2 UCRT64 terminal**
2. Navigate to the project folder:
   ```bash
   cd /c/Users/George/Desktop/personal-finance-manager
   ```
3. Build the project:
   ```bash
   g++ -std=c++17 -Wall -Wextra -Iinclude src/Transaction.cpp src/FinanceManager.cpp main.cpp -o finance.exe
   ```
4. Run the program (from the UCRT64 terminal, or any shell with `C:/msys64/ucrt64/bin`
   first on `PATH`; otherwise it may crash on startup because it picks up an incompatible
   C++ runtime DLL, e.g. the one shipped with Git for Windows):
   ```bash
   ./finance.exe
   ```

Alternatively, use VS Code with the provided `.vscode/tasks.json` to build using `Ctrl+Shift+B`.

## 🔧 Future Improvements

- Group summary by category or month
- Use JSON or SQLite for better data handling
- Unit tests using Google Test or Catch2
- Graphical interface using Qt (advanced)

## 📦 License

This project is released under the MIT License.