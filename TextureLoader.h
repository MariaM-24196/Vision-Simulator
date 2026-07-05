// TextureLoader.h
#ifndef TEXTURELOADER_H
#define TEXTURELOADER_H

#include <GL/glew.h>
#include <string>

class TextureLoader 
{
public:
    TextureLoader();
    ~TextureLoader();

    // Incarca o imagine din fisier si o intoarce ca textura OpenGL (GLuint)
    GLuint loadImage(const std::string& filePath);

    // Creeaza un pattern de test (util cand nu este incarcata nicio imagine).â
    GLuint createTestPattern();

    // Eliberarea texturii OpenGL
    void freeTexture(GLuint textureId);

    // Curatare generala (in acest moment nu exista resurse persistente)
    void cleanup();

    const std::string& getLastError() const { return lastError; }

    // Utilitar: verifica existenta fisier/folder.
    static bool fileExists(const std::string& path);

private:
    std::string lastError;
};

#endif