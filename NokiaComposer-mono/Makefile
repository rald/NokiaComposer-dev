nokia_composer.exe: nokia_composer.c
	gcc nokia_composer.c -o nokia_composer.exe \
	-I. -I../SDL2/include -I../SDL2/include/SDL2 \
	-L. -L../SDL2/bin -L../SDL2/lib \
	-lmingw32 -lSDL2main -lSDL2 -mwindows

clean:
	rm -f nokia_composer.exe
