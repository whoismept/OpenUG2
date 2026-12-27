package com.example.openug2;

import org.libsdl.app.SDLActivity;

/** SDL's activity runs the game: it loads these libraries and calls main() on its own thread. */
public class OpenUG2Activity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }
}
