// main.cpp
#include "VisionSimulator.h"
#include <iostream>

int main() 
{
    std::cout << "========================================" << std::endl;
    std::cout << "   VISION SIMULATOR - PROIECT LICENTA   " << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Simulator ochelari de vedere" << std::endl;
    std::cout << "Autor: Munteanu Maria" << std::endl;
    std::cout << "========================================\n" << std::endl;

    VisionSimulator simulator;

    // Initializeaza cu rezolutie buna
    if (!simulator.initialize(1280, 720, "Vision Simulator - Proiect Licenta")) 
    {
        std::cerr << "Eroare la initializarea simulatorului!" << std::endl;
        return -1;
    }

    // Ruleaza aplicatia
    simulator.run();

    std::cout << "\n========================================" << std::endl;
    std::cout << "   Aplicatie inchisa cu succes!   " << std::endl;
    std::cout << "========================================" << std::endl;

    return 0;
}