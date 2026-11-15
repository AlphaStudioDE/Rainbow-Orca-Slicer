#ifndef slic3r_VWSGenerator_hpp_
#define slic3r_VWSGenerator_hpp_

#include <functional>

namespace Slic3r {

class PrintObject;
class TreeSupport;

namespace VWSSupport {

void generate_spider_vein_support(
    PrintObject &print_object,
    TreeSupport *tree_support,
    std::function<void()> throw_on_cancel);

} // namespace VWSSupport
} // namespace Slic3r

#endif
