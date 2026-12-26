#include "LevelLoadSafety.h"
#include "LinuxVideoBackend.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <limits>
#include <vector>
#include <string>

int main() {
    using namespace LevelLoadSafety;
    auto rejected=[](auto operation){try{operation();}catch(const MemoryError&){return true;}return false;};
    assert(checkedCells(10,20,32)==200);
    assert(rejected([]{checkedCells(0,10,32);}));
    assert(rejected([]{checkedCells(4096,4096,32);}));
    assert(rejected([]{checkedCells(std::numeric_limits<int>::max(),2,32);}));
    assert(rejected([]{checkObjects(200001);}));
    assert(rejected([]{checkCoordinate(std::numeric_limits<float>::infinity(),0);}));
    assert(canAppend(2,2,2,6));
    assert(!canAppend(2,std::numeric_limits<std::size_t>::max(),2,6));
    const auto previous=readLimit;
    {ScopedReadLimit outer(16);checkReadSize(16);
     {ScopedReadLimit inner(4);assert(rejected([]{checkReadSize(5);}));}
     assert(readLimit==16);}
    assert(readLimit==previous);
    using LinuxVideoBackend::plan;
    using Drivers=std::vector<std::string>;
    assert(plan("","","wayland",true,true,true,true)==(Drivers{"wayland","x11"}));
    assert(plan("","","x11",false,true,true,true)==(Drivers{"x11"}));
    assert(plan("x11","","wayland",true,true,true,true)==(Drivers{"x11"}));
    assert(plan("","wayland","x11",false,true,true,true)==(Drivers{"wayland"}));
    assert(plan("","","wayland",true,true,false,true)==(Drivers{"x11"}));
}
