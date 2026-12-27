HDRS += src/platform_android.h

# Compile the Android path on a desktop host. Run it with OPENUG2_ANDROID_FILES set to a folder that holds NFSU2.
android-host: $(SRC) $(HDRS) src/generated_world_debug_shaders.h src/generated_shaders.h android/platform_android.c ios/include/openssl/sha.h
	@mkdir -p build
	$(CC) -Iios/include $(CFLAGS) -DN2_GLES -DN2_ANDROID $(SDL_CFLAGS) $(SRC) android/platform_android.c -o build/nfsu2-android-host $(SDL_LIBS) -lGLESv2 $(shell pkg-config --libs libpng) -lz -lm
android-check:
	bash android/tools/check_android.sh
.PHONY: android-host android-check
