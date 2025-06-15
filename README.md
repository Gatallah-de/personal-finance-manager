# Personal Finance Manager (C++)

A simple console-based personal finance management system written in modern C++ using Object-Oriented Programming principles.

## 💡 Features

- Add income and expenses
- List all transactions
- Calculate and display current balance
- Persist data to file (`data.txt`)
- Load saved data on startup

## 📁 Project Structure

```
PersonalFinanceManager/
├── include/                # Header files
│   ├── Transaction.h
│   └── FinanceManager.h
├── src/                    # Source files
│   ├── Transaction.cpp
│   └── FinanceManager.cpp
├── main.cpp                # Entry point
├── data.txt                # Data file for transactions
├── README.md               # Project description
└── .vscode/tasks.json      # VS Code build configuration
```

## 🛠️ Build Instructions (MSYS2 / Windows)

1. Open **MSYS2 UCRT64 terminal**
2. Navigate to the project folder:
   ```bash
   cd /c/Users/George/Desktop/PersonalFinanceManager
   ```
3. Build the project:
   ```bash
   g++ -std=c++17 -Iinclude src/Transaction.cpp src/FinanceManager.cpp main.cpp -o finance.exe
   ```
4. Run the program:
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