/* SPECTER: utilitarios de gain staging da Scarlett (item 18) */
#include "core/gain_stage.h"
#include <cmath>

namespace spook {

double
suggested_gain_db (double peak_db)
{
	const double target = -18.0;
	if (peak_db < target) { return 0.0; }
	return target - peak_db;
}

double
gain_db_to_factor (double gain_db)
{
	double v = (double) std::exp ((double) gain_db / 20.0);
	if (v < 0.0) { v = 0.0; }
	if (v > 1.0) { v = 1.0; }
	return v;
}

double
factor_to_gain_db (double factor)
{
	double v = (double) std::log ((double) factor) * 20.0;
	return v;
}

} // namespace spook