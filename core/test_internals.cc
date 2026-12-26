
#include <catch2/catch_test_macros.hpp>

#include "Storage.hh"
#include "Compare.hh"
#include "Grouping.hh"
#include "Kernel.hh"
#include "Exceptions.hh"
#include "PatternStore.hh"
#include "modules/xperm_new.h"
#include "properties/AntiCommuting.hh"
#include "properties/AntiSymmetric.hh"
#include "properties/Coordinate.hh"
#include "properties/Indices.hh"
#include "properties/Integer.hh"
#include "properties/KroneckerDelta.hh"
#include "properties/NonCommuting.hh"
#include "properties/Symmetric.hh"
#include <functional>
#include <random>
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

static void declare_indices(Kernel& k)
	{
	k.inject_property(new Indices(), k.ex_from_string("{m,n,p}"), k.ex_from_string("vector"));
	k.inject_property(new Indices(), k.ex_from_string("{a,b}"), k.ex_from_string("spinor"));
	}

static pattern_t pattern_of(Kernel& k, const std::string& expr)
	{
	return k.patterns->pattern_of(k.ex_from_string(expr)->begin());
	}

TEST_CASE("C++: patterns", "[patterns]")
	{
	Kernel k;
	declare_indices(k);
	k.inject_property(new Coordinate(), k.ex_from_string("{t}"), 0);
	auto same = [&](const char *one, const char *two) {
		return pattern_of(k, one)==pattern_of(k, two);
		};

	// Of an index, only the type counts.
	REQUIRE( same("A_{m}", "A_{n}") );
	REQUIRE( same("A_{m}", "A^{n}") );
	REQUIRE( !same("A_{m}", "A_{a}") );
	REQUIRE( !same("A_{m}", "A_{z}") );
	REQUIRE( !same("A_{m}", "A_{m n}") );
	REQUIRE( same("A_{z}", "A_{y}") );
	REQUIRE( !same("A_{z}", "A_{1}") );
	REQUIRE( same("A_{2}", "A^{t}") );
	REQUIRE( !same("A_{z}", "A(z)") );
	// Multipliers do not count, names and the order of arguments do.
	REQUIRE( same("A", "3 A") );
	REQUIRE( !same("A", "B") );
	REQUIRE( !same("f(A, B)", "f(B, A)") );
	// All sums have the same pattern, and so have all products.
	REQUIRE( same("A + B", "C + D + E") );
	REQUIRE( same("A B", "C D E") );
	REQUIRE( !same("A B", "A + B") );
	REQUIRE( same("f(A + B)", "f(C + D + E)") );

	auto ex = k.ex_from_string("A_{m}");
	const PatternKey& key = k.patterns->key(k.patterns->pattern_of(ex->begin()));
	REQUIRE( key.kind == PatternKey::kind_t::node );
	REQUIRE( *key.name == "A" );
	REQUIRE( key.children.size() == 1 );
	REQUIRE( k.patterns->key(key.children[0]).kind == PatternKey::kind_t::index_typed );
	REQUIRE( *k.patterns->key(key.children[0]).name == "vector" );
	REQUIRE_THROWS( k.patterns->key(k.patterns->size()) );
	}

TEST_CASE("C++: labels are kept and cleared", "[patterns]")
	{
	Kernel k;
	declare_indices(k);
	auto ex = k.ex_from_string("f(g(A_{m}), h(B + q(C)))");
	Ex::iterator f=ex->begin(), g=ex->child(f, 0), A=ex->child(g, 0), h=ex->child(f, 1), sum=ex->child(h, 0);
	Ex::iterator q=ex->child(sum, 1), C=ex->child(q, 0);
	auto is_set = [](Ex::iterator it) { return it.node->label.is_set(); };

	// Labels are only set on request, and nothing below a sum is needed.
	REQUIRE( !is_set(f) );
	k.patterns->pattern_of(f);
	REQUIRE( (is_set(f) && is_set(g) && is_set(A) && is_set(h) && is_set(sum)) );
	REQUIRE( (!is_set(q) && !is_set(C)) );
	k.patterns->pattern_of(q);

	// A change clears what is above it, and nothing else, and not beyond a sum.
	ex->set_name(C, "D");
	REQUIRE( (!is_set(C) && !is_set(q) && is_set(sum) && is_set(f)) );
	ex->set_name(A, "B");
	REQUIRE( (!is_set(A) && !is_set(g) && !is_set(f) && is_set(ex->child(A, 0)) && is_set(h)) );
	REQUIRE( k.patterns->consistent(f) );

	// Changing a multiplier has no influence.
	k.patterns->pattern_of(f);
	multiply(A->multiplier, 3);
	REQUIRE( (is_set(A) && k.patterns->consistent(f)) );

	// Copies keep their labels, also when moved into another tree.
	Ex copy(g);
	REQUIRE( is_set(copy.begin()) );
	Ex::iterator in=ex->append_child(h, g);
	REQUIRE( (is_set(in) && is_set(ex->child(in, 0)) && !is_set(h)) );
	REQUIRE( k.patterns->consistent(f) );
	}

TEST_CASE("C++: labels and properties", "[patterns]")
	{
	Kernel k;
	auto ex = k.ex_from_string("A_{m}");
	const uint32_t gen=k.patterns->generation();
	REQUIRE( k.patterns->key(k.patterns->pattern_of(ex->child(ex->begin(), 0))).kind == PatternKey::kind_t::index_other );
	k.patterns->pattern_of(ex->begin());

	// Labels from before a change of properties do not count any more.
	declare_indices(k);
	REQUIRE( k.patterns->generation() != gen );
	const pattern_t A=k.patterns->pattern_of(ex->begin());
	REQUIRE( k.patterns->key(k.patterns->key(A).children[0]).kind == PatternKey::kind_t::index_typed );
	REQUIRE( k.patterns->consistent(ex->begin()) );

	// Neither do those of another kernel, also if that no longer exists.
	{
		Kernel other;
		other.patterns->pattern_of(ex->begin());
		REQUIRE( other.patterns->consistent(ex->begin()) );
		REQUIRE( k.patterns->consistent(ex->begin()) );
	}
	REQUIRE( k.patterns->key(k.patterns->key(k.patterns->pattern_of(ex->begin())).children[0]).kind == PatternKey::kind_t::index_typed );
	}

TEST_CASE("C++: labels below an index", "[patterns]")
	{
	// The type of an index can depend on anything below it, also in a sum.
	Kernel k, other;
	auto ex = k.ex_from_string("A_{f(B + g(C))}");
	Ex::iterator top=ex->begin(), f=ex->child(top, 0), sum=ex->child(f, 0), g=ex->child(sum, 1), C=ex->child(g, 0);
	k.patterns->pattern_of(sum);
	REQUIRE( sum.node->label.ignores_children() );
	k.patterns->pattern_of(top);
	other.patterns->pattern_of(sum);
	REQUIRE( !sum.node->label.ignores_children() );
	REQUIRE( top.node->label.is_set() );
	ex->set_name(C, "D");
	REQUIRE( !f.node->label.is_set() );
	REQUIRE( !top.node->label.is_set() );
	}

// Are the links between the nodes at and below the given one all right?
static bool intact(const Ex::tree_node *n, int depth=0)
	{
	const Ex::tree_node *prev=0;
	size_t num=0;
	for(const Ex::tree_node *ch=n->first_child; ch!=0; ch=ch->next_sibling) {
		if(ch->parent!=n || ch->prev_sibling!=prev || ++num>1000 || depth>1000 || !intact(ch, depth+1))
			return false;
		prev=ch;
		}
	return n->last_child==prev;
	}

TEST_CASE("C++: labels stay correct in random changes", "[patterns]")
	{
	Kernel k, other;
	declare_indices(k);
	std::mt19937 rng(42);
	auto rnd = [&](size_t n) { return static_cast<size_t>(rng() % n); };
	const char *starts[] = { "f(A_{m n}, g(B, C + D_{a}), Q R_{p} S)", "q(A_{f(B + C)} B, B + g(h(C)), \\partial_{m}{A_{n} B})" };
	const char *names[]  = { "A", "B", "f", "g", "\\sum", "\\prod", "m", "a" };
	const str_node::parent_rel_t rels[] = { str_node::p_sub, str_node::p_super, str_node::p_none };

	for(int round=0; round<400; ++round) {
		auto ex  = k.ex_from_string(starts[round%2]);
		auto src = k.ex_from_string(starts[(round/2)%2]);
		for(int step=0; step<60; ++step) {
			std::vector<Ex::iterator> nodes;
			for(Ex::iterator it=ex->begin(); it!=ex->end(); ++it)
				nodes.push_back(it);
			// Request some labels, sometimes from the other kernel.
			for(int i=0; i<3; ++i)
				(rnd(4)==0 ? other : k).patterns->pattern_of(nodes[rnd(nodes.size())]);
			Ex::iterator s=src->begin();
			s+=rnd(src->size());
			k.patterns->pattern_of(s);

			Ex::iterator one=nodes[rnd(nodes.size())], two=nodes[rnd(nodes.size())];
			const bool top      = one==ex->begin();
			const bool disjoint = !ex->is_in_subtree(one, two) && !ex->is_in_subtree(two, one);
			const bool small    = nodes.size()<60;
			const str_node node(names[rnd(8)]);
			const size_t op=rnd(38);
			INFO("operation " << op);
			switch(op) {
				case 0:  ex->set_name(one, names[rnd(8)]); break;
				case 1:  ex->set_parent_rel(one, rels[rnd(3)]); break;
				case 2:  ex->set_bracket(one, str_node::b_square); break;
				case 3:  if(small) ex->append_child(one, s); break;
				case 4:  if(small) ex->prepend_child(one, s); break;
				case 5:  if(small) ex->append_child(one, str_node("A")); break;
				case 6:  if(!top && small) ex->insert_subtree(one, s); break;
				case 7:  if(!top && small) ex->insert_subtree_after(one, s); break;
				case 8:  if(!top && small) ex->insert(one, str_node("B")); break;
				case 9:  if(!top) ex->erase(one); break;
				case 10: ex->erase_children(one); break;
				case 11: if(!top) ex->replace(one, s); break;
				case 12: ex->replace(one, str_node("C")); break;
				case 13: if(!top) ex->flatten(one); break;
				case 14: if(!top && small) ex->wrap(one, str_node("f")); break;
				case 15: if(disjoint) ex->reparent(one, two); break;
				case 16: if(disjoint) ex->move_after(one, two); break;
				case 17: if(disjoint) ex->move_before(one, two); break;
				// FIXME: move_ontop breaks the tree if the source is directly next to the target.
				case 18: if(disjoint && one.node->next_sibling!=two.node && two.node->next_sibling!=one.node)
					ex->move_ontop(one, two);
					break;
				case 19: if(disjoint) ex->swap(one, two); break;
				case 20: if(ex->number_of_children(one)>1) ex->swap(Ex::sibling_iterator(ex->begin(one))); break;
				case 21: ex->sort(ex->begin(one), ex->end(one)); break;
				case 22: if(!top) { cdb_tree out=ex->move_out(one); ex->move_in_as_nth_child(ex->begin(), 0, out); } break;
				case 23: if(!top) ex->erase_right_siblings(one); break;
				case 24: if(!top) ex->erase_left_siblings(one); break;
				case 25: if(small) ex->append_child(one, node); break;
				case 26: if(small) ex->prepend_child(one, node); break;
				case 27: if(small) ex->prepend_child(one, str_node("A")); break;
				case 28: if(!top && small) ex->insert(one, node); break;
				case 29: if(small) ex->insert(ex->begin(one), node); break;
				case 30: if(small) ex->insert(ex->end(one), str_node("A")); break;
				case 31: if(!top && small) ex->insert_after(one, node); break;
				case 32: if(!top && small) ex->insert_after(one, str_node("A")); break;
				case 33: if(disjoint) ex->move_before(Ex::sibling_iterator(one), Ex::sibling_iterator(two)); break;
				case 34: if(!top && small && one!=ex->begin(ex->parent(one))) { cdb_tree in(s); ex->move_in(one, in); } break;
				case 35: ex->subtree_sort(ex->begin(one), ex->end(one),
				                          [](Ex::iterator a, Ex::iterator b) { return *b->name < *a->name; }); break;
				case 36: Ex::modify(one, [&](str_node& n) { n.name=node.name; }); break;
				case 37: if(small) ex->append_child(one); break;
				}
			REQUIRE( intact(ex->begin().node) );
			REQUIRE( k.patterns->consistent(ex->begin()) );
			REQUIRE( other.patterns->consistent(ex->begin()) );
			}
		}
	}

static void indices(Kernel& k, const std::string& names, const std::string& args)
	{
	k.inject_property(new Indices(), k.ex_from_string(names), k.ex_from_string(args));
	}

static void vector_spinor(Kernel& k)
	{
	indices(k, "{m,n}", "vector");
	indices(k, "{a,b}", "spinor");
	}

TEST_CASE("C++: labels which cannot match", "[patterns]")
	{
	// Whenever the comparator finds a match between two subtrees, their labels have to allow it.
	auto values_tr = [](Kernel& k) {
		k.inject_property(new Coordinate(), k.ex_from_string("{t,r}"), 0);
		indices(k, "{m,n}", "name=vector, values={t,r}");
		};
	auto values_other_set = [](Kernel& k) {
		indices(k, "{a,b}", "spinor");
		indices(k, "{m,n}", "name=vector, values={a,c}");
		};
	auto integer_indices = [](Kernel& k) {
		indices(k, "{m,n}", "name=vector, values={1,2,3}");
		};
	auto undeclared_integer = [](Kernel& k) {
		k.inject_property(new Integer(), k.ex_from_string("{z,w}"), k.ex_from_string("1..3"));
		};
	auto fixed_position = [](Kernel& k) {
		indices(k, "{m,n}", "name=vector, position=fixed");
		};
	struct case_t {
		const char                   *rule, *ex;
		std::function<void(Kernel&)>  declare;
		};
	const std::vector<case_t> cases = {
		{ "A_{m}",              "A_{n}, A_{a}, B_{m}",                     vector_spinor },
		{ "A_{z}",              "A_{n}, A_{a}, A_{w}, A_{1}, B_{z}",       vector_spinor },
		{ "A_{m?}",             "A_{n}, A_{a}, A_{w}, A_{1}, A(n)",        vector_spinor },
		{ "A??",                "A_{n}, f(B, C) + 3 Q",                    vector_spinor },
		{ "f(A??, B)",          "f(C, B) + f(D E, B) + f(B, C) + g(C, B)", nullptr },
		{ "A?_{m}",             "A_{n}, B_{m}, C_{a}, D_{m n}",            vector_spinor },
		{ "\\partial_{m}{B??}", "\\partial_{n}{A B}, \\partial_{a}{C}",    vector_spinor },
		{ "A B",                "A B C + Q",                               nullptr },
		{ "B + C",              "A + B + C",                               nullptr },
		{ "A_{1}",              "X^{m}, X^{t}, A_{1}, A_{2}",              values_tr },
		{ "X^{t}",              "X^{m}, X^{t}, A_{1}, A_{2}",              values_tr },
		{ "X^{m}",              "X^{m}, X^{t}, X^{r}, X_{t}, A_{1}",       values_tr },
		{ "A#",                 "A18 + B",                                 nullptr },
		{ "A18",                "A# + A18 + B",                            nullptr },
		{ "3 A_{m}",            "A_{n}, 3 A_{n}, A_{a}",                   vector_spinor },
		{ "A_{m} B_{m}",        "A_{n} B_{n}, A_{m} B_{n}",                vector_spinor },
		// Values from another index set (Compare.cc, values() branch).
		{ "X^{m}",              "X^{a}, X^{b}, X^{c}, X^{n}, X^{q}",       values_other_set },
		// Integer values via Indices(values={..}) and via Integer.
		{ "A_{m}",              "A_{1}, A_{2}, A_{7}, A_{n}, A_{z}",       integer_indices },
		{ "A_{z}",              "A_{1}, A_{2}, A_{7}, A_{w}, A_{q}",       undeclared_integer },
		// Free-position indices against arguments and the other position.
		{ "A_{m}",              "A(n), A^{n}, A(z), A(m)",                 vector_spinor },
		{ "A_{m} B_{m}",        "A_{n} B(n), A_{n} B^{n}",                 vector_spinor },
		{ "A(m)",               "A_{n}, A(n), A_{m}",                      vector_spinor },
		{ "A_{m}",              "A^{n}, A_{n}",                            fixed_position },
		// Range wildcards and nested patterns.
		{ "A_{#}",              "A_{m n}, A_{m}, A, B_{m}",                vector_spinor },
		{ "f(g(A??), C)",       "f(g(B), C) + f(g(B C), C) + f(h(B), C)",  nullptr },
		{ "A?(B)",              "f(B) + g(B) + f(C) + f(B, C)",            nullptr },
		{ "A?",                 "A + B + A B + A + C + f(A)",              nullptr },
		{ "A?(B, C)",           "B C, f(B, C), B + C, f(C, B)",            nullptr },
		{ "f(2)",               "f(2) + f(3) + f(x)",                      nullptr },
		// Sums in index positions are implicit patterns too.
		{ "A_{z}",              "A_{m+n}, A_{w}, A_{n}",                   vector_spinor },
		{ "A_{m+n}",            "A_{z}, A_{p+q}, A_{m}",                   vector_spinor },
		{ "A_{\\dot{m}}",       "A_{\\dot{n}}, A_{\\dot{a}}, A_{n}",       vector_spinor },
		// A range wildcard covers only its own parent's children; a repeated
		// name wildcard still has its children matched (each list has one
		// non-match and one match).
		{ "f(A_{#}, B)",        "f(A_{m}, C), f(A_{m n}, B)",              nullptr },
		{ "f(g(#), B)",         "f(g(C), h(D)), f(g(C), B)",               nullptr },
		{ "f(A?(B), A?(C))",    "f(g(B), g(D)), f(g(B), g(C))",            nullptr },
		{ "f(A_{m?}, m?(B))",   "f(A_{n}, n(D)), f(A_{n}, n(B))",          nullptr },
		// Values which are not in the position of an index.
		{ "A_{m}",              "A(1), A(2), A(7), A(x)",                  integer_indices },
		{ "X_{m}",              "X(t), X(r), X(s), X^{t}",                 values_tr },
		// Numbered and bracketed indices.
		{ "A_{m1 m#}",          "A_{m2 m3}, A_{m1 m2}, A_{m# m1}",         nullptr },
		{ "A_{(m n)}",          "A_{m n}, A_{(m n)}, A_{(a b)}",           vector_spinor },
		};
	auto is_match = [](Ex_comparator::match_t m) {
		return m==Ex_comparator::match_t::subtree_match || m==Ex_comparator::match_t::match_index_less
		       || m==Ex_comparator::match_t::match_index_greater;
		};
	size_t num_match=0, num_allowed=0, num_all=0;
	for(const case_t& one: cases)
		for(const case_t& two: cases) {
			Kernel k;
			if(one.declare) one.declare(k);
			auto rule = k.ex_from_string(one.rule);
			auto ex   = k.ex_from_string(two.ex);
			for(Ex::iterator r=rule->begin(); r!=rule->end(); ++r)
				for(Ex::iterator e=ex->begin(); e!=ex->end(); ++e) {
					Ex_comparator comp(k.properties);
					const bool match   = is_match(comp.equal_subtree(r, e));
					const bool allowed = k.patterns->could_match(k.patterns->pattern_of(r), k.patterns->pattern_of(e));
					INFO( Ex(r) << " and " << Ex(e) << " with rule " << one.rule );
					REQUIRE( (allowed || !match) );
					num_match+=match; num_allowed+=allowed; ++num_all;
					}
			}
	// Labels should not allow much more than what matches.
	INFO( num_match << " match, " << num_allowed << " allowed, of " << num_all );
	CHECK( 2*num_allowed < 5*num_match );
	}

TEST_CASE("C++: rule table", "[patterns]")
	{
	Kernel k;
	vector_spinor(k);
	typedef RuleTable::lhs_t lhs_t;
	auto pat = [&](const char *s) { return pattern_of(k, s); };
	const std::vector<lhs_t> rules = {
		{ lhs_t::kind_t::prod,   { pat("A_{m}"), pat("B_{m}") } },
		{ lhs_t::kind_t::single, { pat("A_{n}") } },
		{ lhs_t::kind_t::prod,   { pat("A_{m}"), pat("A_{n}") } },
		{ lhs_t::kind_t::single, { pat("A??") } },
		{ lhs_t::kind_t::sum,    { pat("C"), pat("D") } },
		};
	auto table = k.patterns->rule_table(rules);
	REQUIRE( k.patterns->rule_table(rules) == table );
	typedef std::vector<uint32_t> list;
	REQUIRE( table->rules_for(pat("A_{m}")) == list{1, 3} );
	REQUIRE( table->rules_for(pat("A_{a}")) == list{3} );
	REQUIRE( table->rules_for(pat("A B")) == list{0, 2, 3} );
	REQUIRE( table->rules_for(pat("A + B")) == list{3, 4} );

	auto has_needed = [&](uint32_t rule, const char *s) {
		RuleTable::children_t c;
		table->collect(k.ex_from_string(s)->begin(), c);
		return table->has_needed(rule, c);
		};
	REQUIRE( has_needed(0, "A_{m} C B_{n}") );
	REQUIRE( !has_needed(0, "A_{m} C B_{a}") );
	// Needs two different factors with the same pattern.
	REQUIRE( !has_needed(2, "A_{m} B_{n}") );
	REQUIRE( has_needed(2, "A_{m} B_{n} A_{m}") );
	REQUIRE( has_needed(4, "D + E + C") );
	REQUIRE( !has_needed(4, "D + E") );
	}

TEST_CASE("C++: contractions in the rule table", "[patterns]")
	{
	Kernel k;
	k.inject_property(new Indices(), k.ex_from_string("{m,n,p,q}"), k.ex_from_string("vector"));
	// Whether the rule table lets us try a rule with this product as its left-hand side.
	auto tried = [&](const char *rule, const char *object) {
		auto lhs = k.ex_from_string(rule), ob = k.ex_from_string(object);
		RuleTable::lhs_t l;
		l.kind=RuleTable::lhs_t::kind_t::prod;
		for(auto f=lhs->begin(lhs->begin()); f!=lhs->end(lhs->begin()); ++f)
			l.patterns.push_back(k.patterns->pattern_of(f));
		l.find_contractions(lhs->begin());
		auto table = k.patterns->rule_table({l});
		RuleTable::children_t c;
		table->collect(ob->begin(), c);
		REQUIRE( table->has_needed(0, c) );
		return table->has_contractions(0, ob->begin(), c);
		};
	REQUIRE( tried("A_{m n} B_{n p}", "A_{m n} B_{n p}") );
	REQUIRE( tried("A_{m n} B_{n p}", "B_{p m} C A_{n p}") );
	REQUIRE( tried("A_{m n} B_{n p}", "A_{m p} A_{p n} B_{n m}") );
	// Contracted at other children, with another factor, or not at all.
	REQUIRE( !tried("A_{m n} B_{n p}", "A_{n m} B_{n p}") );
	REQUIRE( !tried("A_{m n} B_{n p}", "A_{m n} B_{p m} C_{n p}") );
	REQUIRE( !tried("A_{m n} B_{n p}", "A_{m n} B_{p q}") );
	// A contraction inside one factor is not one between two factors.
	REQUIRE( !tried("A_{m n} A_{m p}", "A_{m n} A_{p p}") );
	REQUIRE( tried("A_{m n} A_{p m}", "A_{p m} A_{m n}") );
	// All contractions are needed.
	REQUIRE( tried("A_{m n} B_{m n}", "A_{m n} B_{m n}") );
	REQUIRE( !tried("A_{m n} B_{m n}", "A_{m n} B_{m p}") );
	// The same factors, but the contractions make it a different rule.
	REQUIRE( tried("A_{m n} B_{p q}", "A_{m n} B_{p q}") );
	// Here we do not know where the indices go.
	REQUIRE( tried("A_{m n} B??", "A_{m n} B_{p q}") );
	}

TEST_CASE("C++: property lookup by label", "[patterns]")
	{
	// Looking up properties twice, so that the second time the result is found by label, has
	// to give the same as without labels.
	Kernel k;
	auto declare = [&](property *p, const char *pat) { k.inject_property(p, k.ex_from_string(pat), 0); };
	indices(k, "{m,n,p}", "vector");
	indices(k, "{a,b}", "name=spinor, position=fixed");
	indices(k, "{i,j}", "name=numbers, values={1,2}");
	indices(k, "{u,v}", "name=symbols, values={x,q}");
	k.inject_property(new Coordinate(), k.ex_from_string("{t,r}"), 0);
	declare(new KroneckerDelta(), "\\delta^{m}_{n}");
	declare(new KroneckerDelta(), "\\delta^{a}_{b}");
	declare(new Symmetric(),      "\\delta_{a b}");
	// For S, labels are enough, but not for the others, each for another reason.
	for(const char *name: { "S", "T", "U", "V", "W", "X", "Y", "Z" })
		declare(new Symmetric(), (std::string(name)+"_{m n}").c_str());
	declare(new AntiSymmetric(),  "S_{i j}");
	declare(new AntiSymmetric(),  "S_{x y}");
	declare(new AntiSymmetric(),  "T_{a a}");
	declare(new AntiSymmetric(),  "U_{1 2}");
	declare(new AntiSymmetric(),  "V_{u v}");
	declare(new AntiSymmetric(),  "W_{t r}");
	declare(new AntiSymmetric(),  "X_{a}(A)");
	declare(new AntiSymmetric(),  "Y(A)");
	declare(new AntiSymmetric(),  "Z(A,B)");
	k.inject_property(new AntiCommuting(), k.ex_from_string("{\\psi_{a}, \\chi_{a}, \\lambda^{a}}"), 0);

	std::vector<std::shared_ptr<Ex>> exs;
	const char *ind[] = { "m", "n", "a", "b", "i", "1", "2", "3", "u", "t", "r", "c", "d", "x", "z" };
	for(const char *i1: ind) {
		for(const char *i2: ind)
			for(const char *pos: { "_ _", "^ _", "_ ^", "^ ^" })
				for(const char *name: { "\\delta", "S", "T", "U", "V", "W", "X", "Y", "Z" })
					exs.push_back(k.ex_from_string(std::string(name)+pos[0]+"{"+i1+"}"+pos[2]+"{"+i2+"}"));
		}
	for(const char *name: { "S", "T", "U", "V", "W", "X", "Y", "Z" })
		for(const char *args: { "", "(A)", "(A,B)", "(B,A)", "(2 A)", "(m,n)", "(1,1)", "(1,2)", "(t,r)", "(A+B)", "_{m n p}", "_{m}(A)" })
			exs.push_back(k.ex_from_string(std::string(name)+args));

	auto bracket = k.ex_from_string("S_{m n}");
	bracket->set_bracket(bracket->child(bracket->begin(), 0), str_node::b_round);
	exs.push_back(bracket);

	std::vector<std::shared_ptr<Ex>> pairs;
	for(const char *name: { "\\psi", "\\chi", "\\lambda", "\\phi" })
		for(const char *i: { "_{a}", "^{b}", "_{m}", "_{1}", "" })
			pairs.push_back(k.ex_from_string(std::string(name)+i));

	std::vector<const void *> results[3];
	size_t num_found=0;
	for(int round=0; round<3; ++round) {
		k.properties.set_pattern_store(round==0 ? 0 : k.patterns.get());
		auto note = [&](const void *p) { results[round].push_back(p); if(p) ++num_found; };
		for(auto& ex: exs)
			for(bool ignore: { false, true }) {
				note(k.properties.get<KroneckerDelta>(ex->begin(), ignore));
				note(k.properties.get<TableauBase>(ex->begin(), ignore));
				note(k.properties.get<AntiSymmetric>(ex->begin(), ignore));
				}
		for(auto& one: pairs)
			for(auto& two: pairs) {
				int s1=-1, s2=-1;
				const CommutingBehaviour *com=k.properties.get<CommutingBehaviour>(one->begin(), two->begin(), s1, s2, true);
				note(com);
				if(com) note(reinterpret_cast<const void *>(size_t(100*s1+s2+1)));
				}
		}
	REQUIRE( num_found > 300 );
	REQUIRE( results[0]==results[1] );
	REQUIRE( results[0]==results[2] );
	}

TEST_CASE("C++: canonical_perm_ext gives equivalent configurations the same form", "[xperm]")
	{
	// Two tensors with the pair symmetries of a Riemann tensor, symmetric
	// under exchange, with all 8 indices contracted. Points 9 and 10 hold
	// the sign.
	const int n=10;
	using perm_t = std::vector<int>;
	std::vector<perm_t> S = {
		{2,1,3,4,5,6,7,8,10,9}, {1,2,4,3,5,6,7,8,10,9}, {3,4,1,2,5,6,7,8,9,10},
		{1,2,3,4,6,5,7,8,10,9}, {1,2,3,4,5,6,8,7,10,9}, {1,2,3,4,7,8,5,6,9,10},
		{5,6,7,8,1,2,3,4,9,10}
		};

	for(int metric : {1, -1, 0}) {
		// Dummy pairs (1,2), (3,4), ... can be exchanged, and with a metric
		// the two indices of a pair can be exchanged as well.
		std::vector<perm_t> D = {
			{3,4,1,2,5,6,7,8,9,10}, {1,2,5,6,3,4,7,8,9,10}, {1,2,3,4,7,8,5,6,9,10}
			};
		if(metric==1)  D.push_back({2,1,3,4,5,6,7,8,9,10});
		if(metric==-1) D.push_back({2,1,3,4,5,6,7,8,10,9});

		auto canonical = [&](perm_t g) {
			perm_t base={1,2,3,4,5,6,7,8}, dummies=base, gs, res(n);
			for(auto& s: S) gs.insert(gs.end(), s.begin(), s.end());
			int length=8, mQ=metric, none=0;
			canonical_perm_ext(g.data(), n, 1, base.data(), 8, gs.data(), S.size(),
			                   &none, 0, &length, 1, dummies.data(), 8, &mQ,
			                   &none, 0, &none, 0, res.data());
			return res;
			};
		auto then = [&](const perm_t& a, const perm_t& b) {
			perm_t res(n);
			for(int i=0; i<n; ++i) res[i]=b[a[i]-1];
			return res;
			};

		std::mt19937 rnd(1);
		int zeroes=0, others=0;
		for(int i=0; i<300; ++i) {
			perm_t g={1,2,3,4,5,6,7,8,9,10};
			for(int k=7; k>0; --k) std::swap(g[k], g[rnd()%(k+1)]);
			auto form = canonical(g);
			for(int k=0; k<10; ++k) {
				g=then(S[rnd()%S.size()], g);
				g=then(g, D[rnd()%D.size()]);
				}
			CHECK(canonical(g)==form);
			if(form[0]==0) ++zeroes;
			else           ++others;
			}
		CHECK((zeroes>0)==(metric==1)); // antisymmetric pair contracted with a symmetric metric
		CHECK(others>0);
		}
	}
