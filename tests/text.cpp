#include "win_text.hpp"
int main() {
    if(lab::messageUtf8("坎巴拉X",936)!="坎巴拉X")return 1;
    if(lab::messageUtf8("Error: \xbe\xdc\xbe\xf8",936)!="Error: 拒绝")return 2;
    return 0;
}
