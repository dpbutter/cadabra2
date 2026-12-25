
#include <catch2/catch_test_macros.hpp>

#include "Storage.hh"
#include "Compare.hh"
#include "Grouping.hh"
#include "Kernel.hh"
#include <type_traits>
#include <vector>

using namespace cadabra;

TEST_CASE( "C++: Ex equality", "[ex1]" )
	{
	Ex ex1("y");
	Ex ex2("y");
	
	REQUIRE( ex1 == ex2 );
	}

TEST_CASE("C++: Ex comparison", "[ex2]")
	{
	Ex ex1("y");
	Ex ex2("y");

	std::map<Ex, int, tree_exact_less_no_wildcards_obj> mp;
	mp[ex1]=3;
	mp[ex2]=4;

	REQUIRE( mp.size() == 1 );
	}

TEST_CASE("C++: Ex grouping", "[group1]")
	{
	Kernel kernel(true);
	auto ex  = kernel.ex_from_string("{ A_{m n}, B_{m n}, A_{m n}, C_{m n}, B_{m n} }");
	auto grp = group_by_equivalence(*ex, ex->begin());
	
	REQUIRE( grp.size() == 2 );
	REQUIRE( grp[ex->child(ex->begin(), 2)].second == ex->child(ex->begin(), 0) );
	REQUIRE( grp[ex->child(ex->begin(), 4)].second == ex->child(ex->begin(), 1) );
	}

TEST_CASE("C++: advanced Ex grouping", "[group2]")
	{
	Kernel kernel(true);

	equiv_fun_t component_equiv = [](const Ex& ex, Ex::iterator it1, Ex::iterator it2) {
		it1 = ex.child(it1, 1);
		it2 = ex.child(it2, 1);
		return ex.equal_subtree(it1, it2);
		};
	
	auto ex  = kernel.ex_from_string("{ [1, 2] = A_{m n}, [1, 3] = B_{m n}, [1, 4] = A_{m n}, [2, 3] = C_{m n}, [2, 4] = B_{m n} }");
	auto grp2 = group_by_equivalence(*ex, ex->begin(), component_equiv);
	
	REQUIRE( grp2.size() == 2 );
	REQUIRE( grp2[ex->child(ex->begin(), 2)].second == ex->child(ex->begin(), 0) );
	REQUIRE( grp2[ex->child(ex->begin(), 4)].second == ex->child(ex->begin(), 1) );
	}

// Otherwise std::vector copies its elements when it grows.
static_assert(std::is_nothrow_move_constructible<Ex>::value, "Ex can be moved without throwing");

static Ex make_product()
	{
	Ex ex("\\prod");
	ex.append_child(ex.begin(), str_node("A"));
	ex.append_child(ex.begin(), str_node("B"));
	return ex;
	}

TEST_CASE("C++: moving an Ex", "[ex_move]")
	{
	const Ex orig(make_product());

	// Construct.
	Ex a(make_product());
	a.push_history({});
	a.update_state(Ex::result_t::l_applied);
	Ex::iterator top=a.begin();
	Ex b(std::move(a));
	CHECK(b==orig);
	CHECK(b.begin()==top); // same nodes, not a copy
	CHECK(b.state()==Ex::result_t::l_applied);
	CHECK(b.history_size()==1);
	CHECK(a.begin()==a.end());
	CHECK(a.state()==Ex::result_t::l_no_action);
	CHECK(a.history_size()==0);

	// The source can be used again.
	a.set_head(str_node("C"));
	CHECK(a.size()==1);
	CHECK(*a.begin()->name=="C");
	CHECK(b==orig);

	// Assign.
	a=std::move(b);
	CHECK(a==orig);
	CHECK(a.begin()==top);
	CHECK(b.begin()==b.end());

	// A copy is still a copy.
	Ex c(a);
	CHECK(c==orig);
	CHECK(a==orig);
	CHECK(c.begin()!=a.begin());

	// Assign an empty expression and use the result.
	a=Ex();
	CHECK(a.begin()==a.end());
	a.set_head(str_node("D"));
	CHECK(a.size()==1);
	CHECK(*a.begin()->name=="D");

	// Move an empty expression.
	Ex e;
	Ex f(std::move(e));
	CHECK(f.begin()==f.end());
	f.set_head(str_node("E"));
	CHECK(f.size()==1);

	// A vector moves its elements when it grows.
	std::vector<Ex> v;
	v.push_back(make_product());
	top=v[0].begin();
	for(int i=0; i<100; ++i)
		v.push_back(make_product());
	CHECK(v[0].begin()==top);
	for(const auto& ex: v)
		CHECK(ex==orig);
	}
