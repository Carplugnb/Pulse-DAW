/*  libxml2.so.2 의 빈 자리 (arm64 glibc). GPL-3.0-or-later (Pulse).

    묶음의 LLVM 은 libxml2 에 기대지만 Windows 매니페스트를 합칠 때만 부른다. Mesa(llvmpipe)는 그 길로 가지 않으므로
    이름만 있으면 된다. 배포처에 옛 판(so.2)이 없어서, 그럴 때만 이것을 넣는다 (tools/make_wine_runtime.sh). */
#define EMPTY(name) \
    void* name(void) { return 0; }
EMPTY(xmlNewProp)
EMPTY(xmlFreeNs)
EMPTY(xmlDocDumpFormatMemoryEnc)
EMPTY(xmlNewNs)
EMPTY(xmlCopyNamespace)
EMPTY(xmlDocSetRootElement)
EMPTY(xmlFreeDoc)
EMPTY(xmlStrdup)
EMPTY(xmlAddChild)
EMPTY(xmlNewDoc)
EMPTY(xmlFreeNode)
EMPTY(xmlUnlinkNode)
EMPTY(xmlDocGetRootElement)
EMPTY(xmlSetGenericErrorFunc)
EMPTY(xmlReadMemory)
void (*xmlFree)(void*) = 0;
