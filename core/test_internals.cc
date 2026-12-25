
#include <catch2/catch_test_macros.hpp>

#include "Storage.hh"
#include "Compare.hh"
#include "Grouping.hh"
#include "Kernel.hh"
#include "PatternStore.hh"
#include "properties/Coordinate.hh"
#include "properties/Indices.hh"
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
	REQUIRE( same("A_{z}", "A_{1}") );
	REQUIRE( same("A_{z}", "A^{t}") );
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
