#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>
#include "Storage.hh"

namespace cadabra {

	class Properties;

	/// Number of a pattern in a `PatternStore`.
	typedef uint32_t pattern_t;

	/// \ingroup core
	///
	/// Description of a pattern. Contains only what plays a role when deciding whether
	/// expressions could match: multipliers, `content`, brackets, and the names and positions
	/// of indices are not part of it. All sums have the same pattern, and so have all products.

	struct PatternKey {
		enum class kind_t : uint8_t { sum, prod, index_typed, index_other, node };
		kind_t                 kind;
		nset_t::iterator       name;      // node: name of the node; index_typed: Indices::set_name; otherwise name_set.end()
		std::vector<pattern_t> children;  // node only: patterns of the children, in order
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
