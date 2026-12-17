#include "Wallpaper.h"
int main(int argc, char **argv) {
    return argc == 2 && renderEclipse(2560, 1440).save(QString::fromLocal8Bit(argv[1]), "PNG") ? 0 : 1;
}
