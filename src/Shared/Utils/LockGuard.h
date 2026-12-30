#pragma once

#define LOCK_GUARD(m) std::lock_guard BOOST_PP_CAT(lock_guard_, __LINE__){(m)}
