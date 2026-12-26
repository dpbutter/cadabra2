#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <set>
#include <unordered_map>
#include <vector>
#include "Storage.hh"

namespace cadabra {

	class Properties;
	class pattern;

	/// Number of a pattern in a `PatternStore`.
	typedef uint32_t pattern_t;

	/// \ingroup core
	///
	/// Description of a pattern. Contains only what plays a role when deciding whether
	/// expressions could match: multipliers, `content`, brackets, and the names and positions
	/// of indices are not part of it. All sums have the same pattern, and so have all products
	/// (but in the position of an index, they are indices like any other). Coordinates, numbers
	/// and indices which contain a wildcard are kept apart from other indices; the last ones by name.

	struct PatternKey {
		enum class kind_t : uint8_t { sum, prod, index_typed, index_other, index_value, index_wildcard, node };
		kind_t                 kind;
		nset_t::iterator       name;      // node, index_wildcard: name of the node; index_typed: Indices::set_name; otherwise name_set.end()
		std::vector<pattern_t> children;  // node only: patterns of the children, in order
		};

	class PatternStore;

	/// \ingroup core
	///
	/// Tells which of a list of substitution rules could match a node, given the pattern of that
	/// node and of its children. Depends only on the patterns of the left-hand sides. See
	/// `PatternStore::rule_table`.

	class RuleTable {
		public:
			/// The left-hand side of a rule. For products and sums, contains the patterns of the
			/// factors or terms, which can match in any order; otherwise, the pattern itself.
			struct lhs_t {
				enum class kind_t : uint8_t { any, single, prod, sum };
				kind_t                 kind;
				std::vector<pattern_t> patterns;

				/// Child `child1` of factor `factor1` and child `child2` of factor `factor2` are the
				/// same index. For products only; does not have to be complete.
				struct contraction_t {
					uint32_t factor1, child1, factor2, child2;
					bool operator==(const contraction_t& o) const
						{
						return factor1==o.factor1 && child1==o.child1 && factor2==o.factor2 && child2==o.child2;
						}
					};
				std::vector<contraction_t> contractions;

				/// Set `contractions` for a product.
				void find_contractions(const Ex::iterator_base& prod);

				bool operator==(const lhs_t& other) const
					{
					return kind==other.kind && patterns==other.patterns && contractions==other.contractions;
					}
				};

			RuleTable(PatternStore&, const std::vector<lhs_t>&);

			/// The rules (by their position in the list, in order) which could match a node with this
			/// pattern, without looking at the factors or terms of a product or sum.
			const std::vector<uint32_t>& rules_for(pattern_t);

			/// Collects which factors or terms of rules occur in a product or sum.
			struct children_t {
				std::vector<uint64_t> once, twice;

				/// Contractions between the factors, one bit for each. Collected when first needed.
				bool                  contractions_known=false;
				std::vector<uint64_t> contractions;
				struct index_t {
					const std::string *name;
					const void        *factor;
					const uint64_t    *ends;
					};
				std::vector<index_t>  indices;
				};
			void collect(const Ex::iterator_base& prod_or_sum, children_t&);
			/// Does the product or sum have all factors or terms which this rule needs?
			bool has_needed(uint32_t rule, const children_t&) const;
			/// Does the product have factors which are contracted in the way this rule needs? To be
			/// called after `collect`, for the same product.
			bool has_contractions(uint32_t rule, const Ex::iterator_base& prod, children_t&);

		private:
			struct need_t {
				uint32_t word;
				uint64_t once, twice;  // bits which have to occur, and those which have to occur more than once
				};
			struct entry_t {
				bool                   rules_known=false, bits_known=false, ends_known=false;
				std::vector<uint32_t>  rules;
				/// Per child: the contractions of which it can be the first end (`contraction_words` words),
				/// and those of which it can be the second (ditto). Empty if there are none at all.
				std::vector<uint64_t>  ends;
				};
			/// Two factors which match these patterns, with the same index at these children.
			struct contraction_t {
				pattern_t pattern1, pattern2;
				uint32_t  child1, child2;
				};

			entry_t&        entry(pattern_t);
			const uint64_t *bits(pattern_t);
			const std::vector<uint64_t>& ends(pattern_t);
			void            collect_contractions(const Ex::iterator_base& prod, children_t&);

			PatternStore&                    store;
			std::vector<lhs_t>               rules;
			std::vector<std::vector<need_t>> needs;     // per rule
			std::vector<pattern_t>           children;  // different patterns of factors and terms; each has one bit
			size_t                           words;
			std::vector<contraction_t>         contractions;         // the different ones; each has one bit
			std::vector<std::vector<uint64_t>> needs_contractions;   // per rule; empty if it needs none
			size_t                             contraction_words;
			std::deque<entry_t>              entries;   // per pattern of a node; does not move when it grows
			std::vector<uint64_t>            bits_;     // ditto, `words` for each
		};

	/// \ingroup core
	///
	/// Gives a number to every pattern which occurs, so that expressions with different numbers
	/// (labels) are known to have a different pattern. Owned by the Kernel, as the type of an
	/// index depends on the properties.
	///
	/// The label of a node is computed when `pattern_of` is called, and is then kept in the node
	/// (see `node_label`). The tree clears labels when a change makes them invalid. Numbers are
	/// only meaningful as long as `generation` stays the same; all patterns are discarded when
	/// the properties change. The generation is part of the label in the node, and no two stores
	/// have the same one, so labels from before a change or from another kernel are recognised.

	class PatternStore {
		public:
			explicit PatternStore(const Properties&);
			PatternStore(const PatternStore&)=delete;
			PatternStore& operator=(const PatternStore&)=delete;

			/// The pattern of the subtree at the given node.
			pattern_t pattern_of(const Ex::iterator_base&);

			/// Could a rule with the first pattern as its left-hand side, or as part of that, match an
			/// object with the second pattern? If this returns false, then
			/// `Ex_comparator::equal_subtree` with its default settings does not find a match.
			bool      could_match(pattern_t rule, pattern_t object)
				{
				if(rule<matches.size() && object<matches[rule].size() && matches[rule][object]!=0)
					return matches[rule][object]==1;
				return could_match_(rule, object);
				}

			/// Description of a node which determines the outcome of matching patterns for which
			/// `position_label_suffices` holds: its label, together with the positions of its children. Returns
			/// 0 if there is no such description, or when called while computing a label.
			uint64_t position_label(const Ex::iterator&);
			/// Does it only depend on `position_label` whether the pattern of a property matches a node?
			bool     position_label_suffices(const pattern&);

			/// Get the table for a list of rules, given their left-hand sides. Shared by all lists of
			/// rules with the same patterns.
			std::shared_ptr<RuleTable> rule_table(const std::vector<RuleTable::lhs_t>&);

			/// The description of a pattern; throws std::out_of_range if there is no such pattern.
			const PatternKey& key(pattern_t) const;
			/// Number of patterns in the store. They are numbered from 0.
			size_t size() const;
			/// Changes whenever the patterns are discarded. Brings the store up to date first.
			uint32_t generation();

			/// Compute the pattern of each labelled node at or below the given one from scratch, and
			/// return false if any of the labels is wrong, or is set while one it depends on is not.
			/// For debugging.
			bool consistent(const Ex::iterator_base&);
			/// Throw an InternalError if the labels at or below the given node are not consistent,
			/// and then set all of them, so that the next check has something to check.
			void debug_check(const Ex::iterator&);

		private:
			typedef Ex::tree_node node_t;

			struct key_hash_t {
				size_t operator()(const PatternKey&) const;
				};
			struct key_equal_t {
				bool operator()(const PatternKey&, const PatternKey&) const;
				};

			const Properties& properties;
			uint64_t          properties_version;
			uint32_t          generation_;

			std::unordered_map<PatternKey, pattern_t, key_hash_t, key_equal_t> ids;
			std::vector<const PatternKey *>                                    keys;     // point into `ids`
			std::vector<pattern_t>                                             pending;  // used by `label`

			int                                                                labelling; // depth of calls of `label`
			/// For `position_label`, per pattern: does it have children which can be a value of
			/// an index? 0 not known, 1 yes, 2 no.
			std::vector<uint8_t>                                               value_children;

			/// Results of `could_match`, first by rule, then by object: 0 not known, 1 yes, 2 no.
			std::vector<std::vector<uint8_t>>                                  matches;

			struct lhs_hash_t {
				size_t operator()(const std::vector<RuleTable::lhs_t>&) const;
				};
			std::unordered_map<std::vector<RuleTable::lhs_t>, std::shared_ptr<RuleTable>, lhs_hash_t> tables;

			/// What the values of indices of a certain type can be.
			struct index_values_t {
				bool                          any=false;  // not known
				std::set<const std::string *> names;      // names of the values
				std::set<const std::string *> sets;       // types of the values which are indices themselves

				/// Can it take values which are not numbers?
				bool other_than_numbers() const
					{
					return any || names.size()>1 || (names.size()==1 && **names.begin()!="1");
					}
				};
			std::unordered_map<const std::string *, index_values_t> index_values;

			bool                  could_match_(pattern_t rule, pattern_t object);
			bool                  compare(const PatternKey& rule, const PatternKey& object);
			const index_values_t& values_of(const std::string *set_name);

			/// Discard all patterns if the properties have changed.
			void      sync();
			/// Is the label of this node one which this store has given to it?
			bool      current(const node_t *) const;
			/// Set the label of this node, and of all those which it depends on.
			pattern_t label(node_t *);
			/// Set labels on all nodes below an index.
			void      label_below_index(node_t *);
			pattern_t find_or_add(PatternKey&&);
			void      describe(const node_t *, PatternKey&) const;
			/// As `label`, but does not look at labels or set them.
			pattern_t compute(const node_t *);
			bool      consistent_(const node_t *);
		};

	}
