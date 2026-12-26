#include <sstream>
#include "Cleanup.hh"
#include "Exceptions.hh"
#include "Functional.hh"
#include "IndexClassifier.hh"
#include "algorithms/substitute.hh"
#include "properties/Indices.hh"

#define DBG_MACRO_NO_WARNING 
#define DBG_MACRO_DISABLE
#include "dbg.h"

// #define DEBUG "substitute.cc"
#include "Debug.hh"


using namespace cadabra;

substitute::Rules substitute::replacement_rules = substitute::Rules();
size_t substitute::cache_hits   = 0;
size_t substitute::cache_misses = 0;

substitute::substitute(const Kernel& k, Ex& tr, Ex& args_, bool partial)
	: Algorithm(k, tr), comparator(k.properties), args(args_), sort_product_(k, tr), partial(partial)
	{
	if(args.is_empty()) 
		throw ArgumentException("substitute: Replacement rule is an empty expression.");

	// Stopwatch sw;
	// sw.start();

	// Check if args are present in global_rules
	// bool skipchecks = k.replacement_rules->is_present(args);
	bool skipchecks = replacement_rules.is_present(args);
	if(skipchecks) ++cache_hits;
	else           ++cache_misses;

	// std::cerr << cache_hits << " vs " << cache_misses << std::endl;
	
	// skip if args have already been checked
	if (!skipchecks) {
		cadabra::do_list(args, args.begin(), [&](Ex::iterator arrow) {
			//args.print_recursive_treeform(std::cerr, arrow);
			if(*arrow->name!="\\arrow" && *arrow->name!="\\equals")
				throw ArgumentException("substitute: Argument is neither a replacement rule nor an equality.");

			sibling_iterator lhs=args.begin(arrow);
			sibling_iterator rhs=lhs;
			rhs.skip_children();
			++rhs;

			if(*lhs->name=="") { // replacing a sub or superscript
				lhs=args.flatten_and_erase(lhs);
				}
			if(*rhs->name=="") { // replacing with a sub or superscript
				rhs=args.flatten_and_erase(rhs);
				}

			try {
				if(lhs->multiplier!=rat_one) {
					throw ArgumentException("substitute: No numerical pre-factors allowed on lhs of replacement rule.");
					}
				// test validity of lhs and rhs
				iterator lhsit=lhs, stopit=lhs;
				stopit.skip_children();
				++stopit;
				while(lhsit!=stopit) {
					if(lhsit->is_object_wildcard()) {
						if(tr.number_of_children(lhsit)>0) {
							throw ArgumentException("substitute: Object wildcards cannot have child nodes.");
							}
						}
					++lhsit;
					}
				lhsit=rhs;
				stopit=rhs;
				stopit.skip_children();
				++stopit;
				while(lhsit!=stopit) {
					if(lhsit->is_object_wildcard()) {
						if(tr.number_of_children(lhsit)>0) {
							throw ArgumentException("substitute: Object wildcards cannot have child nodes.");
							}
						}
					++lhsit;
					}

				// check whether there are dummies.
				IndexClassifier ic(kernel);
				IndexClassifier::index_map_t ind_free, ind_dummy;
				ic.classify_indices(lhs, ind_free, ind_dummy);
				lhs_contains_dummies[arrow]= ind_dummy.size()>0;
				ind_free.clear();
				ind_dummy.clear();
				if(rhs!=tr.end()) {
					ic.classify_indices(rhs, ind_free, ind_dummy);
					rhs_contains_dummies[arrow]=ind_dummy.size()>0;
					}
				}
			catch(std::exception& er) {
				throw ArgumentException(std::string("substitute: Index error in replacement rule. ")+er.what());
				}
			return true;
			});
		replacement_rules.store(args, lhs_contains_dummies, rhs_contains_dummies);
		}
	else {
		replacement_rules.retrieve(args, lhs_contains_dummies, rhs_contains_dummies);
		}

	// sw.stop();
	// std::cerr << "preparation took " << sw << std::endl;
	}

substitute::rule_t substitute::make_rule(iterator arrow)
	{
	rule_t rule;
	rule.arrow=arrow;
	rule.lhs=tr.begin(arrow);
	if(*rule.lhs->name=="\\conditional") {
		rule.lhs=tr.begin(rule.lhs);
		rule.conditions=rule.lhs;
		rule.conditions.skip_children();
		++rule.conditions;
		}
	else rule.conditions=tr.end();
	rule.any_name = rule.lhs->is_object_wildcard() || rule.lhs->is_name_wildcard() || rule.lhs->name->size()==0;
	rule.dummies  = lhs_contains_dummies[arrow];
	return rule;
	}

void substitute::prepare_rules()
	{
	rules.clear();
	std::vector<RuleTable::lhs_t> patterns;
	cadabra::do_list(args, args.begin(), [&](Ex::iterator arrow) {
		rules.push_back(make_rule(arrow));
		const iterator& lhs=rules.back().lhs;
		RuleTable::lhs_t pat;
		if(*lhs->name=="\\prod" || *lhs->name=="\\sum") {
			pat.kind = *lhs->name=="\\prod" ? RuleTable::lhs_t::kind_t::prod : RuleTable::lhs_t::kind_t::sum;
			for(sibling_iterator ch=args.begin(lhs); ch!=args.end(lhs); ++ch)
				pat.patterns.push_back(kernel.patterns->pattern_of(ch));
			if(pat.kind==RuleTable::lhs_t::kind_t::prod)
				pat.find_contractions(lhs);
			}
		else if(lhs->name->size()==0)
			pat.kind=RuleTable::lhs_t::kind_t::any;
		else {
			pat.kind=RuleTable::lhs_t::kind_t::single;
			pat.patterns.push_back(kernel.patterns->pattern_of(lhs));
			}
		patterns.push_back(std::move(pat));
		return true;
		});
	table=kernel.patterns->rule_table(patterns);
	table_generation=kernel.patterns->generation();
	comparator.set_pattern_store(kernel.patterns.get());
	}

bool substitute::can_apply(iterator st)
	{
	// If the rules can change while we work, or with this setting of the comparator, simply try all rules.
	if(&args==&tr || comparator.get_value_matches_index()) {
		Ex::iterator found = cadabra::find_in_list(args, args.begin(), [&](Ex::iterator arrow) {
			return can_apply_rule(make_rule(arrow), st) ? arrow : Ex::iterator(args.end());
			});
		return found!=args.end();
		}

	const pattern_t pattern=kernel.patterns->pattern_of(st);
	if(!table || table_generation!=kernel.patterns->generation())
		prepare_rules();

#ifdef CADABRA_DEBUG_LABELS
	// Check that the rules which are skipped do not match.
	{
	const std::vector<uint32_t>& try_rules=table->rules_for(pattern);
	table->collect(st, children);
	comparator.set_pattern_store(0);
	for(uint32_t i=0; i<rules.size(); ++i) {
		const bool composite = *rules[i].lhs->name=="\\prod" || *rules[i].lhs->name=="\\sum";
		if(std::find(try_rules.begin(), try_rules.end(), i)!=try_rules.end())
			if(!composite || (table->has_needed(i, children) && table->has_contractions(i, st, children))) continue;
		if(can_apply_rule(rules[i], st))
			throw InternalError("substitute: skipped a rule which can be applied");
		}
	comparator.set_pattern_store(kernel.patterns.get());
	}
#endif

	bool collected=false;
	for(uint32_t i: table->rules_for(pattern)) {
		// The pattern of an index does not contain its name.
		if(rules[i].lhs->name!=st->name && !rules[i].any_name) continue;
		if(*rules[i].lhs->name=="\\prod" || *rules[i].lhs->name=="\\sum") {
			if(!collected) {
				table->collect(st, children);
				collected=true;
				}
			if(!table->has_needed(i, children) || !table->has_contractions(i, st, children)) continue;
			}
		if(can_apply_rule(rules[i], st)) return true;
		}
	return false;
	}

bool substitute::can_apply_rule(const rule_t& rule, iterator st)
	{
	const iterator& lhs=rule.lhs;
	if(lhs->name!=st->name && !rule.any_name)
		return false;

	// Only clear once we know that we need the comparator; most rules
	// are rejected by the test above.
	comparator.clear();
	Ex_comparator::match_t ret;
	comparator.lhs_contains_dummies=rule.dummies;

	//	HERE: we need to have one entry point for matching, which dispatches depending
	// on whether we have a normal node, a product, a sum or a sibling range with
	// sibling wildcards. We also need a simple notation (and an exception at top
	// level for plus and prod).
	//
	//	> ex:=A+B+C+D;
	// A + B + C + D
	// > substitute(_, $B+C -> Q$)

	if(*lhs->name=="\\prod")     ret=comparator.match_subproduct(tr, lhs, tr.begin(lhs), st, rule.conditions);
	else if(*lhs->name=="\\sum") ret=comparator.match_subsum(tr, lhs, tr.begin(lhs), st, rule.conditions);
	else {
		DEBUGLN( std::cerr << "substitute::can_apply: testing " << lhs << " against " << st << std::endl; );
		ret=comparator.match_subtree(tr, lhs, st, rule.conditions);
		}

	if(ret != Ex_comparator::match_t::subtree_match &&
	      ret != Ex_comparator::match_t::match_index_less &&
	      ret != Ex_comparator::match_t::match_index_greater)
		return false;

	use_rule=rule.arrow;
	// If we are not matching a partial sum or partial product, need to check that all
	// terms or factors are accounted for.
	if(!partial) {
		if(*lhs->name=="\\prod") {
			if(*st->name!="\\prod")
				return false;

			DEBUGLN(std::cerr << "substitute::can_apply: partial=false, so "
					  << comparator.factor_locations.size()
					  << " has to equal "
					  << tr.number_of_children(st) << std::endl;)
			if(comparator.factor_locations.size()!=tr.number_of_children(st))
				return false;
			}
		else {
			// If lhs is not a product, then we need to check that the node in the
			// expression we act on does not sit inside a product (and hence has
			// more factors).
			return tr.is_head(st) || (*tr.parent(st)->name)!="\\prod";
			}
		}

	return true;
	}

Algorithm::result_t substitute::apply(iterator& st)
	{
	DEBUGLN( std::cerr << "substitute::apply at " << Ex(st) << std::endl; )

//	dbg(comparator.replacement_map);
//	for(auto& rule: comparator.replacement_map)
//		std::cerr << "* " << rule.first << " -> " << rule.second << std::endl;

	sibling_iterator arrow=use_rule;
	iterator lhs=tr.begin(arrow);
	iterator rhs=lhs;
	rhs.skip_children();
	++rhs;
	if(*lhs->name=="\\conditional")
		lhs=tr.begin(lhs);

	// We construct a new tree 'repl' which is a copy of the rhs of the
	// replacement rule, and then replace nodes and subtrees in there
	// based on how the pattern matching went.
	Ex repl(rhs);
	IndexClassifier ic(kernel);
	IndexClassifier::index_map_t ind_free, ind_dummy, ind_forced;

	if(rhs_contains_dummies[use_rule]) {
		ic.classify_indices(repl.begin(), ind_free, ind_dummy);
		//std::cerr << "rhs contains dummies " << ind_dummy.size() << std::endl;
		}
	else {
		//std::cerr << "rhs does not contain dummies" << std::endl;
		}

	// Stage 1: Replace all patterns on the rhs of the rule with the
	// objects they matched.
	
	// Keep track of all indices which _have_ to stay what they are, in ind_forced.
	// Keep track of insertion points of subtrees.
	// NOTE: this does not yet insert the replacement into the main tree!

	iterator it=repl.begin();
	iterator object;

	std::vector<iterator> subtree_insertion_points;
	while(it!=repl.end()) {
		// For some reason 'a?' is not found!?! Well, that's presumably because _{a?} does not
		// match ^{a?}. (though this does match when we write 'i' instead of a?.

		auto matched = comparator.matched_to(it);

		//std::cerr << "consider element of repl " << Ex(it) << std::endl;
		if(matched.found()) { // name wildcards
			DEBUGLN( std::cerr << "wildcard replaced: " << loc->first << " -> " << loc->second << std::endl; )

			// When a replacement is made here, and the index is actually
			// a dummy in the replacement, we screw up the ind_dummy
			// map. Then, at the next step, when conflicting dummies are
			// relabelled, things go wrong.  Solution: in this case, the
			// index under consideration should be taken out of ind_dummy.
			// This is easy, because we can just throw out all indices
			// with the original name.

			ind_dummy.erase(Ex(it));

			str_node::bracket_t remember_br=it->fl.bracket;
			if(matched.without_children() || (it->is_name_wildcard() && !it->is_index()) ) {
				// a?_{i j k} type patterns should only replace the head
				// TODO: should we replace brackets here too?
				DEBUGLN( std::cerr << "stripped replacing " << it
							<< " with " << (*loc).second.begin() << " * " << *it->multiplier << std::endl; );
				str_node node=matched.node();
				// See the comment below about multipliers.
				multiply(it->multiplier, *node.multiplier);
				repl.modify(it, [&](str_node& n) {
					n.name=node.name;
					n.fl=node.fl;
					});
				}
			else {
				// Consider "A? -> 3 A?". If "A?" matches "2 C", then the replacement
				// map will contain "A? mapsto 2 C". The rhs of the rule contains
				// "3 A?" which should be changed to "3*2 C". After that, this "6 C"
				// will get inserted into the tree in Stage 2 below.
				multiplier_t mt=*it->multiplier;
				DEBUGLN( std::cerr << "replacing " << it
							<< " with " << (*loc).second.begin() << " * " << mt << std::endl; );
				// it=tr.replace_index(it, (*loc).second.begin()); //, true);
				Ex subtree = matched.subtree();
				it=repl.replace_index(it, subtree.begin()); //, true);
				multiply(it->multiplier, mt);
				}
			repl.set_bracket(it, remember_br);
			if(rhs_contains_dummies[use_rule])
				ind_forced.emplace(it, it);
			++it;

			}
		else if(comparator.object_matched_to(it->name, object)) { // object wildcards
			//std::cerr << "srule : " << Ex(it) << std::endl;
			multiplier_t tmpmult=*it->multiplier; // remember target multiplier
			iterator tmp= repl.insert_subtree(it, object);

			DEBUGLN( std::cerr << "subtree replaced: " << repl << std::endl; );
			
			repl.modify(tmp, [&](str_node& n) {
				n.fl.bracket=it->fl.bracket;
				n.fl.parent_rel=it->fl.parent_rel;
				});
			it=repl.erase(it);
			multiply(tmp->multiplier, tmpmult);
			
			DEBUGLN( std::cerr << "subtree replaced 2: " << repl << std::endl; );

			subtree_insertion_points.push_back(tmp);
			IndexClassifier::index_map_t ind_subtree_free, ind_subtree_dummy;
			// FIXME: as in the name wildcard case above, we only need these
			// next three lines if there are wildcards in the rhs.
			ic.classify_indices(tmp, ind_subtree_free, ind_subtree_dummy);
			ind_forced.insert(ind_subtree_free.begin(), ind_subtree_free.end());
			ind_forced.insert(ind_subtree_dummy.begin(), ind_subtree_dummy.end());
			}
		else ++it;
		}

	// If the replacement contains dummies, avoid clashes introduced when
	// free indices in the replacement (induced from the original expression)
	// take values already used for the dummies.
	//
	// Note: the dummies which clash with other factors in a product are
	// not replaced here, but rather in the next step.
	// std::cerr << ind_dummy.size() << std::endl;
	if(ind_dummy.size()>0) {

		DEBUGLN( std::cerr << "avoid dummy clashes" << std::endl; );

		IndexClassifier::index_map_t must_be_empty;
		ic.determine_intersection(ind_forced, ind_dummy, must_be_empty);
		IndexClassifier::index_map_t::iterator indit=must_be_empty.begin();
		IndexClassifier::index_map_t added_dummies;
		// std::cerr << must_be_empty.size() << " dummies have to be relabelled" << std::endl;
		while(indit!=must_be_empty.end()) {
			Ex the_key=indit->first;
			const Indices *dums=kernel.properties.get<Indices>(indit->second, true);
			if(dums==0) {
				std::ostringstream str;
				str << "Need to know an index set for " << Ex(*indit->second) << ".";
				throw ConsistencyException(str.str());
				}
			Ex relabel=ic.get_dummy(dums, &ind_dummy, &ind_forced, &added_dummies);
			added_dummies.emplace(relabel, (*indit).second);
			do {
				// std::cerr << "replace index " << *(indit->second->name) << " with " << *(relabel.begin()->name) << std::endl;
				repl.replace_index(indit->second,relabel.begin(), true);
				++indit;
				//				txtout << *(indit->first.begin()->name) << " vs " << *(the_key.begin()->name) << std::endl;
				}
			while(indit!=must_be_empty.end() && tree_exact_equal(&kernel.properties, indit->first,the_key,-1));
			}
		}

	// After all replacements have been done, we need to cleanup the
	// replacement tree.

	DEBUGLN( std::cerr << "replacement before cleanup:\n" << repl << std::endl; );
	
	cleanup_dispatch_deep(kernel, repl);

	DEBUGLN( std::cerr << "after cleanup:\n" << repl << std::endl; );


	// Stage 2: Now we can insert the right-hand side of the rule into
	// the original tree.

	repl.set_bracket(repl.begin(), st->fl.bracket);
	bool rename_replacement_dummies_called=false;

	// Now we do the actual replacement, putting the "repl" in the tree.
	// If the to-be-replaced object sits in a product, we have to relabel all
	// dummy indices in the replacement which clash with indices in other factors
	// in the product.
	if(*lhs->name=="\\prod") {
		for(unsigned int i=1; i<comparator.factor_locations.size(); ++i)
			tr.erase(comparator.factor_locations[i]);

		// no need to keep repl
		iterator newtr=tr.move_ontop(iterator(comparator.factor_locations[0]),repl.begin());
		multiply(st->multiplier, *newtr->multiplier);
		one(newtr->multiplier);
		if(ind_dummy.size()>0) {
			rename_replacement_dummies(newtr); // do NOW, otherwise the replacement cannot be isolated anymore
			rename_replacement_dummies_called=true;
			}
		if(*rhs->name=="\\prod" && *newtr->name=="\\prod") {
			tr.flatten(newtr);
			tr.erase(newtr);
			}
		if(tr.number_of_children(st)==1) {
			multiply(tr.begin(st)->multiplier, *st->multiplier);
			tr.flatten(st);
			st=tr.erase(st);
			}
		}
	else if(*lhs->name=="\\sum") {
		for(unsigned int i=1; i<comparator.factor_locations.size(); ++i)
			tr.erase(comparator.factor_locations[i]);

		divide(repl.begin()->multiplier, comparator.term_ratio);

		// no need to keep repl
		iterator newtr=tr.move_ontop(iterator(comparator.factor_locations[0]),repl.begin());
		//		multiply(st->multiplier, *newtr->multiplier);
		//		one(newtr->multiplier);
		if(ind_dummy.size()>0) {
			rename_replacement_dummies(newtr); // do NOW, otherwise the replacement cannot be isolated anymore
			rename_replacement_dummies_called=true;
			}

		}
	else {
		DEBUGLN( std::cerr << "move " << repl << " on top of " << st << std::endl; );

		if(!lhs->is_name_wildcard()
			&& !lhs->is_range_wildcard()
			&& !lhs->is_siblings_wildcard()
			&& !lhs->is_autodeclare_wildcard()
			&& !lhs->is_object_wildcard())
			multiply(repl.begin()->multiplier, *st->multiplier);
		
		auto keep_parent_rel=st->fl.parent_rel;
		st=tr.move_ontop(st, repl.begin()); // no need to keep the original repl tree
		tr.set_parent_rel(st, keep_parent_rel);
		}

	if(ind_dummy.size()>0 && !rename_replacement_dummies_called)
		rename_replacement_dummies(st);

	// The replacement is done now.  What is left is to take into
	// account any signs caused by moving factors through each other
	int totsign=1;
	for(unsigned int i=0; i<comparator.factor_moving_signs.size(); ++i) {
		totsign*=comparator.factor_moving_signs[i];
		dbg(i);
		dbg(comparator.factor_moving_signs[i]);
		}
	multiply(st->multiplier, totsign);

	//	// Get rid of numerical '1' factors inside products (this will not clean up
	//	// '1's from a 'q -> 1' type replacement, since in this case 'st' points to the 'q'
	//   // node and we are not allowed to touch the tree above the entry point; these
	//	// things are taken care of by the algorithm class itself).
	//	// FIXME: still needed?
	//	cleanup_dispatch(kernel, tr, st);

	DEBUGLN( std::cerr << tr << std::endl; );

	dbg(tr.begin());
	dbg(subtree_insertion_points.size());

	// Cleanup nests on all insertion points and on the top node.
//	for(unsigned int i=0; i<subtree_insertion_points.size(); ++i) {
//		iterator ip=subtree_insertion_points[i];
//		//std::cerr << *ip->name << std::endl;
//		cleanup_dispatch(kernel, tr, ip);
//		}
//
	cleanup_dispatch(kernel, tr, st);

	dbg("complete");

	return result_t::l_applied;
	}


size_t substitute::cache_size()
	{
	return replacement_rules.size();
	}

void substitute::Rules::store(Ex& rules,
								std::map<iterator, bool>& lhs_contains_dummies,
								std::map<iterator, bool>& rhs_contains_dummies)
	{
	try {
		// if number of stored rules has grown large, clean them up.
		if (properties.size() >= cleanup_threshold) {
			cleanup();
			}
		// If that didn't fix it, double the cleanup_threshold up to max_size
		if (cleanup_threshold != max_size && properties.size() >= cleanup_threshold) {
			if (cleanup_threshold * 2 < max_size) {
				cleanup_threshold *= 2;
				} 
			else {
				cleanup_threshold = max_size;
				}
			}

		std::weak_ptr<Ex> rules_ptr = rules.shared_from_this();
		// properties[rules_ptr] = { lhs_contains_dummies, rhs_contains_dummies };'
		properties.insert(rules_ptr, { lhs_contains_dummies, rhs_contains_dummies });
		// Mark this expression as cached; any change will remove that state
		// and ensure that we do not use the cached expression later.
		rules.update_state(result_t::l_cached);
		}
	catch(const std::bad_weak_ptr& error) {
		return;
		}
	}

void substitute::Rules::retrieve(Ex& rules,
								std::map<iterator, bool>& lhs_contains_dummies,
								std::map<iterator, bool>& rhs_contains_dummies) const
	{
	// Rules::present is assumed to have been called to check that the rules are valid
	std::weak_ptr<Ex> rules_ptr = rules.shared_from_this();
	lhs_contains_dummies = properties.at(rules_ptr).first;
	rhs_contains_dummies = properties.at(rules_ptr).second;
	}


bool substitute::Rules::is_present(Ex& rules) const
	{
	// Look to see if the rules are present in the map
	
	try {
		std::weak_ptr<Ex> rules_ptr = rules.shared_from_this();
		auto rule_it = properties.find(rules_ptr);
		bool rule_found = (rule_it != properties.end());
		if (!rule_found) return false;
		
		// rules should have l_cached set
		bool rule_unchanged = (rules.state() == result_t::l_cached);
		
		// If rule has been changed, erase it.
		if (!rule_unchanged) {
			properties.erase(rule_it);
			return false;
			} 
		else {
			return true;
			}
		}
	catch(const std::bad_weak_ptr& error) {
		return false;
		}
	}

size_t substitute::Rules::size() const
	{
	return properties.size();
	}

void substitute::Rules::cleanup()
	{
	// Erase rules that are pointing to garbage-collected Ex expressions
	// or rules that have possibly been changed.
	for (auto it = properties.begin(); it != properties.end(); ) {
		if (it->first.expired()) {
			it = properties.erase(it);
			} 
		else if (it->first.lock()->state() != result_t::l_cached) {
			it = properties.erase(it);
			}
		else {
			++it;
			}
		}
	}
