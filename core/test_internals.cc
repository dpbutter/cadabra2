
#include <catch2/catch_test_macros.hpp>

#include "Storage.hh"
#include "Compare.hh"
#include "Grouping.hh"
#include "Kernel.hh"
#include "properties/AntiCommuting.hh"
#include "properties/Indices.hh"
#include "properties/NonCommuting.hh"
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

TEST_CASE("C++: exact comparison agrees with exact ordering", "[tree_exact]")
	{
	Kernel k;
	std::vector<std::shared_ptr<Ex>> exs;
	for(auto str: { "m", "n", "m1", "m2", "m#", "m?", "m??", "n?", "2 m", "-m", "2 m?", "1", "2", "-1", "0",
	                "\\dot{m}", "\\dot{n}", "2 \\dot{m}", "\\dot{m?}", "A_{m}", "A^{m}", "A_{m n}", "A_{n m}", "A_{m?}" }) {
		// As an expression, and as a lower and an upper index.
		exs.push_back(k.ex_from_string(str));
		for(auto rel: { "_", "^" }) {
			auto obj=k.ex_from_string(std::string("Z")+rel+"{"+str+"}");
			exs.push_back(std::make_shared<Ex>(Ex::iterator(obj->begin(obj->begin()))));
			}
		}

	tree_exact_less_for_indexmap_obj less;
	for(size_t i=0; i<exs.size(); ++i)
		for(size_t j=0; j<exs.size(); ++j) {
			bool same=!less(*exs[i], *exs[j]) && !less(*exs[j], *exs[i]);
			CAPTURE(i, j);
			REQUIRE( tree_exact_equal(&k.properties, *exs[i], *exs[j], -2, true, -2, true)==same );
			if(i==j) REQUIRE( same );
			// Different names are never equal, whatever the position of the index.
			if(exs[i]->begin()->name!=exs[j]->begin()->name)
				REQUIRE_FALSE( tree_exact_equal(&k.properties, *exs[i], *exs[j], 1, true, -2, true) );
			}
	}

TEST_CASE("C++: signs from moving indices", "[can_swap]")
	{
	Kernel k;
	auto declare = [&](property *p, const char *pat, const char *args) {
		k.inject_property(p, k.ex_from_string(pat), args ? k.ex_from_string(args) : 0);
		};
	declare(new Indices(), "{a,b}", "anti");
	declare(new Indices(), "{c,d}", "anti2");
	declare(new Indices(), "{m,n}", "vector");
	declare(new Indices(), "{p,q}", "noncom");
	declare(new AntiCommuting(), "{a,b}", 0);
	declare(new AntiCommuting(), "{c,d}", 0);
	declare(new NonCommuting(),  "{p,q}", 0);
	declare(new AntiCommuting(), "{x,y}", 0);

	auto sign = [&](const char *one, const char *two) {
		Ex_comparator comp(k.properties);
		return comp.can_swap(k.ex_from_string(one)->begin(), k.ex_from_string(two)->begin(), Ex_comparator::match_t::no_match_less);
		};
	// For products, the sign from the indices is included; Z only serves to make a product.
	REQUIRE( sign("A Z", "B") == 1 );
	REQUIRE( sign("A_{m} Z", "B_{n}") == 1 );
	REQUIRE( sign("A_{a} Z", "B_{m}") == 1 );
	REQUIRE( sign("A_{a} Z", "B_{b}") == -1 );
	REQUIRE( sign("A^{a}_{m} Z", "B_{n b}") == -1 );
	REQUIRE( sign("A_{a b} Z", "B_{b}") == 1 );
	REQUIRE( sign("A_{a b a} Z", "B_{b}") == -1 );
	// Not declared to anti-commute with each other.
	REQUIRE( sign("A_{a} Z", "B_{c}") == 1 );
	REQUIRE( sign("A_{a c} Z", "B_{d b}") == 1 );
	REQUIRE( sign("A_{a c} Z", "B_{d m}") == -1 );
	REQUIRE( sign("A_{p} Z", "B_{q}") == 0 );
	REQUIRE( sign("A_{a p} Z", "B_{q b}") == 0 );
	REQUIRE( sign("A_{a p}", "B_{q b}") == 0 );
	// Without an Indices property.
	REQUIRE( sign("A_{x} Z", "B_{y}") == 1 );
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
