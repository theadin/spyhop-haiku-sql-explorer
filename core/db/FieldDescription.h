#pragma once

#include <mysql.h>

#include "core/model/ResultColumn.h"

namespace spyhop {

// Turns the driver's description of a result column into ours. Include this only from .cpp files of the driver part.
ResultColumn DescribeField(const MYSQL_FIELD& field);

} // namespace spyhop
